#include "TabascoBeacon.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

TabascoBeacon::TabascoBeacon(
    const char* baseUrl,
    const char* sensorCode,
    const char* sensorSecret,
    const char* rootCA,
    uint32_t timeoutMs
)
    : _baseUrl(baseUrl),
      _sensorCode(sensorCode),
      _sensorSecret(sensorSecret),
      _rootCA(rootCA),
      _timeoutMs(timeoutMs)
{
}

bool TabascoBeacon::isAuthenticated() const
{
    if (_accessToken.isEmpty())
        return false;

    uint32_t elapsed = millis() - _tokenIssuedAt;

    return elapsed < _tokenLifetimeMs;
}

void TabascoBeacon::invalidateToken()
{
    _accessToken = "";
    _tokenIssuedAt = 0;
    _tokenLifetimeMs = 0;
}

int TabascoBeacon::getLastHttpStatus() const
{
    return _lastHttpStatus;
}

bool TabascoBeacon::ensureAuthenticated()
{
    if (isAuthenticated())
        return true;

    return authenticate();
}

int TabascoBeacon::post(
    const String& url,
    const String& body,
    String& response,
    bool authenticated
)
{
    response = "";

    if (WiFi.status() != WL_CONNECTED)
    {
        Serial.println("[Beacon] Wi-Fi not connected");
        _lastHttpStatus = -1;
        return _lastHttpStatus;
    }

    WiFiClientSecure client;
    client.setCACert(_rootCA);
    client.setHandshakeTimeout(15);

    HTTPClient http;

    http.setConnectTimeout(_timeoutMs);
    http.setTimeout(_timeoutMs);

    if (!http.begin(client, url))
    {
        Serial.println("[Beacon] HTTP initialization failed");
        _lastHttpStatus = -1;
        return _lastHttpStatus;
    }

    http.addHeader("Content-Type", "application/json");
    http.addHeader("Accept", "*/*");

    if (authenticated)
    {
        http.addHeader(
            "Authorization",
            "Bearer " + _accessToken
        );
    }

    _lastHttpStatus = http.POST(body);

    if (_lastHttpStatus > 0)
    {
        response = http.getString();
    }
    else
    {
        Serial.printf(
            "[Beacon] Network error: %s\n",
            HTTPClient::errorToString(_lastHttpStatus).c_str()
        );
    }

    http.end();

    return _lastHttpStatus;
}

bool TabascoBeacon::authenticate()
{
    invalidateToken();

    Serial.println("[Beacon] Authenticating sensor...");

    JsonDocument request;

    request["sensorCode"] = _sensorCode;
    request["secret"] = _sensorSecret;

    String body;
    serializeJson(request, body);

    String response;

    String url =
        _baseUrl + "/api/auth/sensors/login";

    int status = post(
        url,
        body,
        response,
        false
    );

    if (status != 200)
    {
        Serial.printf(
            "[Beacon] Authentication failed. HTTP %d\n",
            status
        );

        return false;
    }

    JsonDocument result;

    DeserializationError error =
        deserializeJson(result, response);

    if (error)
    {
        Serial.printf(
            "[Beacon] Invalid authentication response: %s\n",
            error.c_str()
        );

        return false;
    }

    String tokenType =
        result["tokenType"].as<String>();

    String token =
        result["accessToken"].as<String>();

    uint32_t expiresIn =
        result["expiresIn"] | 0U;

    if (!tokenType.equalsIgnoreCase("Bearer") ||
        token.isEmpty() ||
        expiresIn == 0 ||
        expiresIn > UINT32_MAX / 1000UL)
    {
        Serial.println("[Beacon] Invalid token response");
        return false;
    }

    _accessToken = token;
    _tokenIssuedAt = millis();

    // Renew the token before its actual expiration
    uint32_t safetyMargin =
        expiresIn > 120 ? 60 : expiresIn / 2;

    _tokenLifetimeMs =
        (expiresIn - safetyMargin) * 1000UL;

    Serial.printf(
        "[Beacon] Authentication successful. "
        "Token expires in %lu seconds\n",
        (unsigned long)expiresIn
    );

    return true;
}

bool TabascoBeacon::ingest(const JsonDocument& payload)
{
    if (!ensureAuthenticated())
        return false;

    String url =
        _baseUrl +
        "/api/sensors/" +
        _sensorCode +
        "/ingest";

    String body;
    serializeJson(payload, body);

    String response;

    int status = post(
        url,
        body,
        response,
        true
    );

    // Retry once if the token is no longer accepted
    if (status == 401)
    {
        Serial.println(
            "[Beacon] Unauthorized. Renewing token..."
        );

        invalidateToken();

        if (!authenticate())
            return false;

        status = post(
            url,
            body,
            response,
            true
        );

        if (status == 401)
            invalidateToken();
    }

    if (status >= 200 && status < 300)
    {
        Serial.printf(
            "[Beacon] Data accepted. HTTP %d\n",
            status
        );

        return true;
    }

    Serial.printf(
        "[Beacon] Ingest failed. HTTP %d\n",
        status
    );

    return false;
}