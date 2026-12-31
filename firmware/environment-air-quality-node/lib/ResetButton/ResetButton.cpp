#include "ResetButton.h"

ResetButton::ResetButton(int pin, uint32_t debounceMs, uint32_t longPressMs)
    : _pin(pin), _debounceMs(debounceMs), _longPressMs(longPressMs)
{
}

void ResetButton::begin()
{
    pinMode(_pin, INPUT_PULLUP);
    _raw = _stable = HIGH;
    _armed = false;
    _rawChangedAt = millis();
}

ButtonEvent ResetButton::update(uint32_t now)
{
    const bool raw = digitalRead(_pin);
    if (raw != _raw)
    {
        _raw = raw;
        _rawChangedAt = now;
    }

    if (_raw != _stable && now - _rawChangedAt >= _debounceMs)
    {
        _stable = _raw;
        if (_stable == LOW)
        {
            _pressedAt = _rawChangedAt;
            _armed = false;
        }
        else
        {
            const bool confirmed = _armed ||
                (_rawChangedAt - _pressedAt >= _longPressMs);
            _armed = false;
            return confirmed ? ButtonEvent::ResetConfirmed : ButtonEvent::ShortPress;
        }
    }

    if (_stable == LOW && _raw == LOW && !_armed &&
        now - _pressedAt >= _longPressMs)
    {
        _armed = true;
        return ButtonEvent::LongPress;
    }

    return ButtonEvent::None;
}
