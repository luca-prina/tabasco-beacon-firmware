#include "StatusLed.h"

StatusLed::StatusLed(int redPin, int greenPin, int bluePin, uint8_t brightness)
    : _redPin(redPin), _greenPin(greenPin), _bluePin(bluePin),
      _brightness(brightness)
{
}

void StatusLed::begin()
{
    // Common cathode is connected to GND; LOW turns each channel off.
    pinMode(_redPin, OUTPUT);
    pinMode(_greenPin, OUTPUT);
    pinMode(_bluePin, OUTPUT);
    digitalWrite(_redPin, LOW);
    digitalWrite(_greenPin, LOW);
    digitalWrite(_bluePin, LOW);
    _lastColor = UINT32_MAX;
    show(0, 0, 0);
    _stateStartedAt = millis();
}

void StatusLed::setState(DeviceState state, uint32_t now)
{
    if (_state == state)
        return;

    _state = state;
    _stateStartedAt = now;
}

uint8_t StatusLed::scale(uint8_t value) const
{
    // Scale the logical color by the configured maximum PWM duty.
    return static_cast<uint8_t>((static_cast<uint32_t>(value) * _brightness + 127U) / 255U);
}

void StatusLed::show(uint8_t red, uint8_t green, uint8_t blue)
{
    const uint32_t color = (static_cast<uint32_t>(red) << 16)
                         | (static_cast<uint32_t>(green) << 8)
                         | static_cast<uint32_t>(blue);
    if (color == _lastColor)
        return;

    // Arduino-ESP32 analogWrite uses hardware LEDC PWM with 8-bit duty
    // by default. A higher duty means more light for a common cathode LED.
    analogWrite(_redPin, scale(red));
    analogWrite(_greenPin, scale(green));
    analogWrite(_bluePin, scale(blue));
    _lastColor = color;
}

void StatusLed::update(uint32_t now)
{
    uint8_t red = 0, green = 0, blue = 0;
    uint32_t blinkMs = 0;

    switch (_state)
    {
        case DeviceState::Starting:          red = green = blue = 255; break;
        case DeviceState::Provisioning:      blue = 255; blinkMs = 500; break;
        case DeviceState::WiFiConnecting:    red = green = 255; blinkMs = 500; break;
        case DeviceState::TimeSynchronizing: green = blue = 255; blinkMs = 500; break;
        case DeviceState::Authenticating:    red = blue = 255; blinkMs = 250; break;
        case DeviceState::Online:            green = 40; break;
        case DeviceState::DataSent:          green = 255; break;
        case DeviceState::WiFiError:         red = 255; blinkMs = 500; break;
        case DeviceState::TimeError:         green = blue = 255; blinkMs = 125; break;
        case DeviceState::ApiError:          red = 255; blinkMs = 125; break;
        case DeviceState::HardwareError:     red = 255; break;
        case DeviceState::ConfigurationError:red = blue = 255; break;
        case DeviceState::Resetting:         red = green = blue = 255; blinkMs = 125; break;
    }

    if (blinkMs && ((now - _stateStartedAt) / blinkMs) % 2 != 0)
        show(0, 0, 0);
    else
        show(red, green, blue);
}
