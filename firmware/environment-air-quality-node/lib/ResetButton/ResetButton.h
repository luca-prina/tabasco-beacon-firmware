#pragma once

#include <Arduino.h>

enum class ButtonEvent
{
    None,
    ShortPress,
    LongPress,
    ResetConfirmed
};

class ResetButton
{
public:
    ResetButton(int pin, uint32_t debounceMs, uint32_t longPressMs);
    void begin();
    ButtonEvent update(uint32_t now);

private:
    int _pin;
    uint32_t _debounceMs;
    uint32_t _longPressMs;
    bool _raw = HIGH;
    bool _stable = HIGH;
    bool _armed = false;
    uint32_t _rawChangedAt = 0;
    uint32_t _pressedAt = 0;
};
