#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <ArduinoJson.h>

#include "config.h"
#include "secrets.h"
#include "certificates.h"
#include "EnvironmentalSensor.h"
#include <TabascoBeacon.h>
#include <StatusLed.h>
#include <ResetButton.h>
#include <BeaconNetworkManager.h>

namespace
{
    TabascoBeacon beacon(
        Config::API_BASE_URL,
        Secrets::SENSOR_CODE,
        Secrets::SENSOR_SECRET,
        ROOT_CA,
        Config::HTTP_TIMEOUT_MS
    );
    StatusLed statusLed(Config::RGB_LED_RED_PIN,
                        Config::RGB_LED_GREEN_PIN,
                        Config::RGB_LED_BLUE_PIN,
                        Config::RGB_LED_BRIGHTNESS);
    ResetButton resetButton(Config::RESET_BUTTON_PIN,
                            Config::BUTTON_DEBOUNCE_MS,
                            Config::BUTTON_LONG_PRESS_MS);

    // The network worker owns Wi-Fi and the API client. BSEC runs in its own task.
    // Only the Arduino loop accesses the LED and the physical button.
    std::atomic<DeviceState> workerState{DeviceState::Starting};
    std::atomic<bool> resetRequested{false};
    bool resetArmed = false;

    void publishState(DeviceState state)
    {
        workerState.store(state);
    }

    bool readMeasurements(JsonDocument& payload)
    {
        if (!EnvironmentalSensor::appendLatest(payload))
            return false;

        payload["source"] = Config::SOURCE;

        Serial.println();
        Serial.println("--------------------------------");
        Serial.println("[Beacon] Sending payload:");
        serializeJsonPretty(payload, Serial);
        Serial.println();
        return true;
    }

    void startTimeSync()
    {
        Serial.println("[NTP] Synchronizing clock...");
        configTime(0, 0, Config::NTP_SERVER_1, Config::NTP_SERVER_2);
    }

    void workerPause(uint32_t milliseconds = 20)
    {
        vTaskDelay(pdMS_TO_TICKS(milliseconds));
    }

    void networkWorker(void*)
    {
        // Construct the portal in its owner task, after Arduino initialization.
        BeaconNetworkManager network(
            Config::SETUP_AP_PREFIX,
            Config::SETUP_AP_PASSWORD,
            Config::WIFI_TIMEOUT_MS,
            Config::RETRY_INTERVAL_MS
        );

        bool networkReady = false;
        bool networkInitAttempted = false;
        uint32_t networkInitFailedAt = 0;
        bool wasConnected = false;
        bool timeReady = false;
        bool timeTimedOut = false;
        uint32_t ntpStartedAt = 0;
        uint32_t ntpFailedAt = 0;

        bool sendAttempted = false;
        uint32_t lastSendFinishedAt = 0;
        uint32_t nextSendInterval = 0;
        bool dataSentPulse = false;

        for (;;)
        {
            // Reset has priority. Do not delete a task in the middle of TLS or
            // a Wi-Fi operation. The UI shows Resetting until this safe point.
            if (resetRequested.load())
            {
                publishState(DeviceState::Resetting);
                beacon.invalidateToken();
                if (network.reset())
                {
                    Serial.println("[SYSTEM] Restarting after Wi-Fi reset");
                    workerPause(Config::RESET_LED_MIN_MS);
                    ESP.restart();
                    return;
                }
                Serial.println("[SYSTEM] Wi-Fi reset failed; retrying");
                workerPause(1000);
                continue;
            }

            uint32_t now = millis();
            if (!networkReady)
            {
                if (!networkInitAttempted ||
                    now - networkInitFailedAt >= Config::RETRY_INTERVAL_MS)
                {
                    networkInitAttempted = true;
                    networkReady = network.begin([]()
                    {
                        publishState(DeviceState::WiFiConnecting);
                    });
                    if (!networkReady)
                        networkInitFailedAt = millis();
                }
                if (!networkReady)
                {
                    publishState(DeviceState::ConfigurationError);
                    workerPause();
                    continue;
                }
            }

            const NetworkState networkState = network.update();
            now = millis();
            if (resetRequested.load())
                continue;

            if (networkState == NetworkState::RestartRequired)
            {
                publishState(DeviceState::WiFiConnecting);
                workerPause(500);
                if (resetRequested.load())
                    continue;
                ESP.restart();
                return;
            }

            if (networkState != NetworkState::Connected)
            {
                if (wasConnected)
                    beacon.invalidateToken();
                wasConnected = timeReady = timeTimedOut = false;
                sendAttempted = dataSentPulse = false;

                switch (networkState)
                {
                    case NetworkState::Provisioning:
                        publishState(DeviceState::Provisioning);
                        break;
                    case NetworkState::Connecting:
                        publishState(DeviceState::WiFiConnecting);
                        break;
                    case NetworkState::Disconnected:
                        publishState(DeviceState::WiFiError);
                        break;
                    case NetworkState::Error:
                        publishState(DeviceState::ConfigurationError);
                        networkReady = false;
                        networkInitFailedAt = now;
                        break;
                    default:
                        break;
                }
                workerPause();
                continue;
            }

            if (!wasConnected)
            {
                wasConnected = true;
                publishState(DeviceState::TimeSynchronizing);
                startTimeSync();
                ntpStartedAt = millis();
                now = ntpStartedAt;
            }

            // A valid retained clock can be used after reconnect. Never send
            // a measurement or initiate TLS with an invalid epoch.
            if (time(nullptr) < 1700000000)
            {
                timeReady = false;
                if (!timeTimedOut && now - ntpStartedAt >= Config::NTP_TIMEOUT_MS)
                {
                    timeTimedOut = true;
                    ntpFailedAt = now;
                    Serial.println("[NTP] Synchronization timeout");
                }
                if (timeTimedOut && now - ntpFailedAt >= Config::RETRY_INTERVAL_MS)
                {
                    startTimeSync();
                    ntpStartedAt = millis();
                    timeTimedOut = false;
                }
                publishState(timeTimedOut ? DeviceState::TimeError : DeviceState::TimeSynchronizing);
                workerPause();
                continue;
            }
            if (!timeReady)
            {
                timeReady = true;
                timeTimedOut = false;
                Serial.println("[NTP] Clock is valid");
            }

            now = millis();
            if (dataSentPulse && now - lastSendFinishedAt >= Config::DATA_SENT_LED_MS)
            {
                dataSentPulse = false;
                publishState(DeviceState::Online);
            }

            if (!sendAttempted || now - lastSendFinishedAt >= nextSendInterval)
            {
                if (resetRequested.load())
                    continue;

                bool success = false;
                // Take the latest sensor sample after any blocking login request.
                bool authenticated = beacon.isAuthenticated();
                if (!authenticated)
                {
                    publishState(DeviceState::Authenticating);
                    authenticated = beacon.authenticate();
                }
                if (resetRequested.load())
                    continue;

                if (authenticated && WiFi.status() == WL_CONNECTED)
                {
                    JsonDocument payload;
                    if (!readMeasurements(payload))
                    {
                        publishState(DeviceState::HardwareError);
                        workerPause(250);
                        continue;
                    }
                    if (resetRequested.load())
                        continue;
                    success = beacon.ingest(payload);
                }
                if (resetRequested.load())
                    continue;

                sendAttempted = true;
                lastSendFinishedAt = millis();
                nextSendInterval = success ? Config::SEND_INTERVAL_MS : Config::RETRY_INTERVAL_MS;
                dataSentPulse = success;
                publishState(success ? DeviceState::DataSent : DeviceState::ApiError);
                if (!success)
                    Serial.println("[Beacon] Operation failed. Retrying later...");
            }
            workerPause();
        }
    }
}

void setup()
{
    Serial.begin(115200);
    Serial.println();
    Serial.println("================================");
    Serial.println("Tabasco Beacon - ESP32");
    Serial.println("BME688 Environmental Sensor (Bosch BSEC2)");
    Serial.printf("Firmware version %s\n", Config::FIRMWARE_VERSION);
    Serial.println("================================");

    statusLed.begin();
    resetButton.begin();
    statusLed.update(millis());

    if (!EnvironmentalSensor::start())
    {
        Serial.println("[SYSTEM] Could not create BME688 worker; restart required");
        publishState(DeviceState::HardwareError);
    }

    // ESP-IDF specifies the stack size in bytes. TLS and portal processing
    // share one worker, so they never run concurrently with each other.
    const BaseType_t result = xTaskCreate(
        networkWorker, "BeaconWorker", Config::WORKER_STACK_BYTES,
        nullptr, 1, nullptr
    );
    if (result != pdPASS)
    {
        Serial.println("[SYSTEM] Could not create network worker; restart required");
        publishState(DeviceState::HardwareError);
    }
}

void loop()
{
    const uint32_t now = millis();
    switch (resetButton.update(now))
    {
        case ButtonEvent::LongPress:
            resetArmed = true;
            Serial.println("[BUTTON] Reset armed; release to clear Wi-Fi settings");
            break;
        case ButtonEvent::ResetConfirmed:
            resetArmed = false;
            resetRequested.store(true);
            Serial.println("[BUTTON] Wi-Fi reset requested");
            break;
        case ButtonEvent::ShortPress:
            Serial.println("[BUTTON] Short press ignored");
            break;
        default:
            break;
    }

    const DeviceState state = (resetArmed || resetRequested.load())
        ? DeviceState::Resetting : workerState.load();
    statusLed.setState(state, now);
    statusLed.update(now);
    delay(10); // Yield to FreeRTOS; no long delays in the UI loop.
}
