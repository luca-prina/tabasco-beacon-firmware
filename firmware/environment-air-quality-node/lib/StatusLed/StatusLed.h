#pragma once

#include <Arduino.h>

enum class DeviceState : uint32_t
{
    Starting,
    Provisioning,
    WiFiConnecting,
    TimeSynchronizing,
    Authenticating,
    Online,
    DataSent,
    WiFiError,
    TimeError,
    ApiError,
    HardwareError,
    ConfigurationError,
    Resetting
};

class StatusLed
{
public:
    StatusLed(int redPin, int greenPin, int bluePin, uint8_t brightness);
    void begin();
    void setState(DeviceState state, uint32_t now);
    void update(uint32_t now);

private:
    int _redPin;
    int _greenPin;
    int _bluePin;
    uint8_t _brightness;
    DeviceState _state = DeviceState::Starting;
    uint32_t _stateStartedAt = 0;
    uint32_t _lastColor = UINT32_MAX;
    uint8_t scale(uint8_t value) const;
    void show(uint8_t red, uint8_t green, uint8_t blue);
};
