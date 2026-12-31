#pragma once

#include <Arduino.h>

namespace Config
{
    constexpr char FIRMWARE_VERSION[] = "0.5.3";

    // Hardware
    constexpr int SDA_PIN = 21;
    constexpr int SCL_PIN = 22;
    constexpr uint8_t BME688_I2C_ADDRESS = 0x77;
    // Common-cathode RGB LED: one 330-ohm resistor per channel.
    constexpr int RGB_LED_RED_PIN = 25;
    constexpr int RGB_LED_GREEN_PIN = 26;
    constexpr int RGB_LED_BLUE_PIN = 33;
    // Maximum PWM duty (0-255). The series resistors limit peak current.
    constexpr uint8_t RGB_LED_BRIGHTNESS = 255;
    constexpr int RESET_BUTTON_PIN = 27;
    constexpr uint32_t BUTTON_DEBOUNCE_MS = 35;
    constexpr uint32_t BUTTON_LONG_PRESS_MS = 5000;

    // Tabasco Beacon
    constexpr char API_BASE_URL[] = "https://api.tabasco-beacon.com";
    constexpr char SOURCE[] = "esp32-test";

    // Prototype setup access point (not the customer's Wi-Fi password).
    constexpr char SETUP_AP_PREFIX[] = "TabascoBeacon-Setup-";
    constexpr char SETUP_AP_PASSWORD[] = "BeaconSetup05";

    // Timing
    constexpr uint32_t SEND_INTERVAL_MS = 60000;
    constexpr uint32_t RETRY_INTERVAL_MS = 15000;
    constexpr uint32_t WIFI_TIMEOUT_MS = 20000;
    constexpr uint32_t NTP_TIMEOUT_MS = 20000;
    constexpr uint32_t HTTP_TIMEOUT_MS = 15000;
    constexpr uint32_t DATA_SENT_LED_MS = 650;
    constexpr uint32_t RESET_LED_MIN_MS = 650;
    constexpr uint32_t WORKER_STACK_BYTES = 16384;

    // NTP
    constexpr char NTP_SERVER_1[] = "pool.ntp.org";
    constexpr char NTP_SERVER_2[] = "time.google.com";
}
