#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

class TabascoBeacon
{
public:
    TabascoBeacon(
        const char* baseUrl,
        const char* sensorCode,
        const char* sensorSecret,
        const char* rootCA,
        uint32_t timeoutMs = 15000
    );

    bool authenticate();

    bool isAuthenticated() const;

    bool ingest(const JsonDocument& payload);

    void invalidateToken();

    int getLastHttpStatus() const;

private:
    String _baseUrl;
    String _sensorCode;
    String _sensorSecret;

    const char* _rootCA;

    String _accessToken;

    uint32_t _timeoutMs;
    uint32_t _tokenIssuedAt = 0;
    uint32_t _tokenLifetimeMs = 0;

    int _lastHttpStatus = 0;

    bool ensureAuthenticated();

    int post(
        const String& url,
        const String& body,
        String& response,
        bool authenticated
    );
};