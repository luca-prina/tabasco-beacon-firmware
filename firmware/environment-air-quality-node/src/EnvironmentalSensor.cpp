#include "EnvironmentalSensor.h"

#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <bsec2.h>
#include <cmath>
#include <ctime>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "config.h"

namespace
{
    constexpr uint32_t MAX_SAMPLE_AGE_MS = 15000;
    constexpr uint32_t NO_SAMPLE_TIMEOUT_MS = 30000;
    constexpr uint32_t STATE_SAVE_INTERVAL_MS = 6UL * 60 * 60 * 1000;
    constexpr time_t MIN_VALID_EPOCH = 1700000000;
    constexpr char STATE_KEY[] = "lp77-33v4d-v2";

    // Load the profile shipped with the pinned Bosch library at build time.
    constexpr uint8_t LP_PROFILE[] = {
        #include <config/bme688/bme688_sel_33v_3s_4d/bsec_selectivity.txt>
    };
    static_assert(sizeof(LP_PROFILE) == BSEC_MAX_PROPERTY_BLOB_SIZE,
                  "Unexpected BSEC2 profile size");

    struct Sample
    {
        float temperature = NAN;
        float humidity = NAN;
        float pressureHpa = NAN;
        float gasResistance = NAN;
        float iaq = NAN;
        float staticIaq = NAN;
        float co2Equivalent = NAN;
        float breathVocEquivalent = NAN;
        int iaqAccuracy = -1;
        uint32_t sampledAtMs = 0;
        time_t sampledAtUtc = 0;
    };

    Bsec2 sensor;
    Sample latest;
    portMUX_TYPE sampleLock = portMUX_INITIALIZER_UNLOCKED;

    bool validClimate(const Sample& sample)
    {
        return std::isfinite(sample.temperature) && std::isfinite(sample.humidity) &&
               std::isfinite(sample.pressureHpa) && sample.pressureHpa > 0;
    }

    void publish(const Sample& sample)
    {
        portENTER_CRITICAL(&sampleLock);
        latest = sample;
        portEXIT_CRITICAL(&sampleLock);
    }

    // Called synchronously by BSEC2 when it produces a new set of outputs.
    void onSample(const bme68xData, const bsecOutputs outputs, Bsec2)
    {
        Sample sample;
        for (uint8_t i = 0; i < outputs.nOutputs; ++i)
        {
            const auto& output = outputs.output[i];
            switch (output.sensor_id)
            {
                case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE:
                    sample.temperature = output.signal;
                    break;
                case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY:
                    sample.humidity = output.signal;
                    break;
                case BSEC_OUTPUT_RAW_PRESSURE:
                    sample.pressureHpa = output.signal;
                    break;
                case BSEC_OUTPUT_RAW_GAS:
                    if (output.signal > 0)
                        sample.gasResistance = output.signal;
                    break;
                case BSEC_OUTPUT_IAQ:
                    sample.iaq = output.signal;
                    sample.iaqAccuracy = output.accuracy;
                    break;
                case BSEC_OUTPUT_STATIC_IAQ:
                    sample.staticIaq = output.signal;
                    break;
                case BSEC_OUTPUT_CO2_EQUIVALENT:
                    sample.co2Equivalent = output.signal;
                    break;
                case BSEC_OUTPUT_BREATH_VOC_EQUIVALENT:
                    sample.breathVocEquivalent = output.signal;
                    break;
                default:
                    break;
            }
        }

        if (validClimate(sample))
        {
            sample.sampledAtMs = millis();
            sample.sampledAtUtc = time(nullptr);
            publish(sample);
        }
    }

    Sample snapshot()
    {
        portENTER_CRITICAL(&sampleLock);
        const Sample sample = latest;
        portEXIT_CRITICAL(&sampleLock);
        return sample;
    }

    bool configureAlgorithm()
    {
        if (!sensor.begin(Config::BME688_I2C_ADDRESS, Wire))
        {
            Serial.println("[BME688] Sensor or BSEC2 initialization failed");
            return false;
        }
        if (!sensor.setConfig(LP_PROFILE))
        {
            Serial.println("[BME688] Could not load Bosch LP profile");
            return false;
        }
        return true;
    }

    bool initialize(Preferences& preferences, bool storageReady)
    {
        if (!configureAlgorithm())
            return false;

        uint8_t state[BSEC_MAX_STATE_BLOB_SIZE] = {};
        if (storageReady && preferences.isKey(STATE_KEY))
        {
            if (preferences.getBytesLength(STATE_KEY) == sizeof(state) &&
                preferences.getBytes(STATE_KEY, state, sizeof(state)) == sizeof(state) &&
                sensor.setState(state))
                Serial.println("[BME688] BSEC state restored");
            else
            {
                Serial.println("[BME688] BSEC state incompatible; restarting calibration");
                if (!configureAlgorithm())
                    return false;
            }
        }

        bsecSensor outputs[] = {
            BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE,
            BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY,
            BSEC_OUTPUT_RAW_PRESSURE,
            BSEC_OUTPUT_RAW_GAS,
            BSEC_OUTPUT_IAQ,
            BSEC_OUTPUT_STATIC_IAQ,
            BSEC_OUTPUT_CO2_EQUIVALENT,
            BSEC_OUTPUT_BREATH_VOC_EQUIVALENT
        };
        if (!sensor.updateSubscription(outputs, sizeof(outputs) / sizeof(outputs[0]),
                                       BSEC_SAMPLE_RATE_LP))
        {
            Serial.println("[BME688] BSEC2 LP subscription failed");
            return false;
        }
        sensor.attachCallback(onSample);
        return true;
    }

    void runSensor(void*)
    {
        Preferences preferences;
        const bool storageReady = preferences.begin("tb-bsec", false);
        if (!storageReady)
            Serial.println("[BME688] BSEC state storage unavailable");

        bool saveAttempted = false;
        uint32_t lastSaveAttempt = 0;
        for (;;)
        {
            if (Wire.begin(Config::SDA_PIN, Config::SCL_PIN, 100000) &&
                initialize(preferences, storageReady))
            {
                Serial.printf("[BME688] Ready at 0x%02X (BSEC2 LP, 3 s)\n", Config::BME688_I2C_ADDRESS);
                const uint32_t startedAt = millis();
                while (true)
                {
                    if (!sensor.run() && (sensor.status < 0 || sensor.sensor.status < 0))
                        break;

                    const Sample sample = snapshot();
                    const uint32_t now = millis();
                    const uint32_t lastSample = validClimate(sample) ? sample.sampledAtMs : startedAt;
                    if (now - lastSample >= NO_SAMPLE_TIMEOUT_MS)
                        break;

                    if (storageReady && sample.iaqAccuracy == 3 && std::isfinite(sample.iaq) &&
                        (!saveAttempted || now - lastSaveAttempt >= STATE_SAVE_INTERVAL_MS))
                    {
                        saveAttempted = true;
                        lastSaveAttempt = now;
                        uint8_t state[BSEC_MAX_STATE_BLOB_SIZE] = {};
                        if (!sensor.getState(state) ||
                            preferences.putBytes(STATE_KEY, state, sizeof(state)) != sizeof(state))
                            Serial.println("[BME688] Could not save BSEC state");
                    }
                    vTaskDelay(pdMS_TO_TICKS(20));
                }
            }

            Serial.printf("[BME688] Retry at 0x%02X (BSEC=%d, sensor=%d)\n",
                          Config::BME688_I2C_ADDRESS, sensor.status, sensor.sensor.status);
            publish(Sample{});
            Wire.end();
            vTaskDelay(pdMS_TO_TICKS(Config::RETRY_INTERVAL_MS));
        }
    }

    void appendFinite(JsonDocument& payload, const char* key, float value)
    {
        if (std::isfinite(value))
            payload[key] = roundf(value * 100.0F) / 100.0F;
    }
}

bool EnvironmentalSensor::start()
{
    return xTaskCreate(runSensor, "BeaconBME688", 12288, nullptr, 1, nullptr) == pdPASS;
}

bool EnvironmentalSensor::appendLatest(JsonDocument& payload)
{
    const Sample sample = snapshot();
    if (!validClimate(sample) || millis() - sample.sampledAtMs > MAX_SAMPLE_AGE_MS ||
        sample.sampledAtUtc < MIN_VALID_EPOCH)
        return false;

    payload["timestamp"] = static_cast<int64_t>(sample.sampledAtUtc);
    appendFinite(payload, "temperature", sample.temperature);
    appendFinite(payload, "humidity", sample.humidity);
    appendFinite(payload, "pressure", sample.pressureHpa);
    appendFinite(payload, "gasResistance", sample.gasResistance);
    appendFinite(payload, "iaq", sample.iaq);
    appendFinite(payload, "staticIaq", sample.staticIaq);
    if (std::isfinite(sample.iaq) && sample.iaqAccuracy >= 0)
        payload["iaqAccuracy"] = sample.iaqAccuracy;
    appendFinite(payload, "co2Equivalent", sample.co2Equivalent);
    appendFinite(payload, "breathVocEquivalent", sample.breathVocEquivalent);
    return true;
}
