#pragma once

#include <ArduinoJson.h>

namespace EnvironmentalSensor
{
    bool start();
    bool appendLatest(JsonDocument& payload);
}
