#include "BeaconNetworkManager.h"
#include "PortalTheme.h"

#include <esp_wifi.h>
#include <cstring>

namespace
{
    // The Wi-Fi driver owns the actual SSID/password in NVS.
    // This flag is set only after a successful portal connection.
    constexpr char NVS_NAMESPACE[] = "tb-network";
    constexpr char NVS_CONFIRMED[] = "confirmed";
}

BeaconNetworkManager::BeaconNetworkManager(const char* apPrefix, const char* apPassword,
                               uint32_t connectTimeoutMs, uint32_t retryIntervalMs)
    : _apName(apPrefix), _apPassword(apPassword),
      _connectTimeoutMs(connectTimeoutMs), _retryIntervalMs(retryIntervalMs)
{
}

bool BeaconNetworkManager::openPreferences()
{
    if (!_preferencesOpen)
        _preferencesOpen = _preferences.begin(NVS_NAMESPACE, false);
    if (!_preferencesOpen)
        Serial.println("[WiFi] Cannot open provisioning NVS namespace");
    return _preferencesOpen;
}

bool BeaconNetworkManager::initializeStation()
{
    // Enable flash-backed Wi-Fi storage before starting the driver.
    WiFi.persistent(true);
    if (!WiFi.mode(WIFI_STA))
        return false;
    WiFi.setAutoReconnect(false); // Retry policy is owned by this class.
    return esp_wifi_set_storage(WIFI_STORAGE_FLASH) == ESP_OK;
}

bool BeaconNetworkManager::hasStationCredentials()
{
    wifi_config_t config = {};
    return esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK &&
           config.sta.ssid[0] != 0;
}

bool BeaconNetworkManager::clearStationCredentials()
{
    if (!initializeStation())
        return false;

    // Keep the station enabled so the cleared configuration can be verified.
    wifi_config_t empty = {};
    empty.sta.threshold.rssi = -127;
    empty.sta.pmf_cfg.capable = true;
    if (esp_wifi_set_config(WIFI_IF_STA, &empty) != ESP_OK)
        return false;
    WiFi.disconnect(false, false);
    wifi_config_t config = {};
    return esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK &&
           config.sta.ssid[0] == 0 && config.sta.password[0] == 0;
}

void BeaconNetworkManager::configurePortal()
{
    _portal.setDebugOutput(false); // Never log submitted passwords.
    _portal.setTitle("Tabasco Beacon - Wi-Fi setup");
    _portal.setCustomHeadElement(PORTAL_THEME);
    _portal.setConfigPortalBlocking(false);
    _portal.setConfigPortalTimeout(0);
    _portal.setConnectTimeout((_connectTimeoutMs + 999) / 1000);
    _portal.setSaveConnectTimeout((_connectTimeoutMs + 999) / 1000);
    _portal.setConnectRetries(1);
    _portal.setBreakAfterConfig(false);
    _portal.setSaveConnect(true);
    _portal.setDisableConfigPortal(true);
    _portal.setWiFiAutoReconnect(false);
    _portal.setRestorePersistent(true);
    _portal.setShowInfoErase(false);
    _portal.setShowInfoUpdate(false);
    const char* menu[] = {"wifi", "wifinoscan"};
    _portal.setMenu(menu, 2);

    _portal.setPreSaveConfigCallback([this]()
    {
        _portalAttempted = true;
        Serial.println("[WiFi] Testing submitted credentials");
        if (_onPortalConnect)
            _onPortalConnect();
    });

    // WiFiManager 2.0.17 invokes this callback before registering its own
    // handlers. Register deny handlers first: hiding menu entries alone
    // does not disable the built-in update/reset endpoints.
    _portal.setWebServerCallback([this]()
    {
        auto deny = [this]()
        {
            _portal.server->send(403, "text/plain", "Not available in this firmware");
        };
        auto ignoreUpload = []() {};
        _portal.server->on(WM_G(R_update), HTTP_ANY, deny);
        _portal.server->on(WM_G(R_updatedone), HTTP_POST, deny, ignoreUpload);
        _portal.server->on(WM_G(R_updatedone), HTTP_ANY, deny);
        _portal.server->on(WM_G(R_wifisave), HTTP_GET, deny);
        _portal.server->on(WM_G(R_erase), HTTP_ANY, deny);
        _portal.server->on(WM_G(R_restart), HTTP_ANY, deny);
        _portal.server->on(WM_G(R_exit), HTTP_ANY, deny);
        _portal.server->on(WM_G(R_close), HTTP_ANY, deny);
        _portal.server->on(WM_G(R_info), HTTP_ANY, deny);
        _portal.server->on(WM_G(R_param), HTTP_ANY, deny);
        _portal.server->on(WM_G(R_paramsave), HTTP_ANY, deny);
    });
}

bool BeaconNetworkManager::begin(std::function<void()> onPortalConnect)
{
    _onPortalConnect = onPortalConnect;
    if (!openPreferences() || !initializeStation())
        return false;

    // Append the full 48-bit eFuse MAC, so setup SSIDs are device-specific.
    // The configured prefix plus 12 hex digits must fit in a 32-byte SSID.
    if (!_apNameFinalized)
    {
        if (_apName.length() > 20)
            return false;
        char suffix[13];
        snprintf(suffix, sizeof(suffix), "%012llX",
                 static_cast<unsigned long long>(ESP.getEfuseMac() & 0xFFFFFFFFFFFFULL));
        _apName += suffix;
        _apNameFinalized = true;
    }
    if (_apName.length() > 32 || strlen(_apPassword) < 8 || strlen(_apPassword) > 63)
    {
        Serial.println("[WiFi] Invalid setup AP configuration");
        return false;
    }

    _configured = _preferences.getBool(NVS_CONFIRMED, false) && hasStationCredentials();
    _connecting = _retryPending = _wasConnected = false;
    configurePortal();

    if (!_configured)
    {
        // Ignore old credentials from other sketches or failed portal attempts.
        if (_preferences.putBool(NVS_CONFIRMED, false) != 1 || !clearStationCredentials())
        {
            Serial.println("[WiFi] Cannot clear unconfirmed Wi-Fi settings");
            return false;
        }
        Serial.println("[WiFi] No confirmed Wi-Fi configuration");
    }
    else
    {
        Serial.println("[WiFi] Confirmed configuration found");
    }
    return true;
}

bool BeaconNetworkManager::startPortal()
{
    _portalAttempted = false;
    // In non-blocking mode startConfigPortal returns false even when started.
    _portal.startConfigPortal(_apName.c_str(), _apPassword);
    if (!_portal.getConfigPortalActive() || !(WiFi.getMode() & WIFI_AP) ||
        WiFi.softAPIP() == IPAddress(0, 0, 0, 0))
    {
        if (_portal.getConfigPortalActive())
            _portal.stopConfigPortal();
        Serial.println("[WiFi] Failed to start setup AP");
        return false;
    }
    Serial.printf("[WiFi] Setup AP: %s\n", _apName.c_str());
    Serial.print("[WiFi] Setup URL: http://");
    Serial.println(WiFi.softAPIP());
    return true;
}

NetworkState BeaconNetworkManager::updatePortal()
{
    if (!_portal.getConfigPortalActive() && !startPortal())
        return NetworkState::Error;

    _portalAttempted = false;
    const bool connected = _portal.process();
    if (connected)
    {
        // The library has tested the credentials and closed the portal.
        // Only now mark the driver's stored configuration as confirmed.
        wifi_config_t saved = {};
        if (!initializeStation() ||
            esp_wifi_get_config(WIFI_IF_STA, &saved) != ESP_OK ||
            saved.sta.ssid[0] == 0 ||
            esp_wifi_set_config(WIFI_IF_STA, &saved) != ESP_OK ||
            _preferences.putBool(NVS_CONFIRMED, true) != 1)
        {
            Serial.println("[WiFi] Could not confirm saved configuration");
            return NetworkState::Error;
        }
        Serial.println("[WiFi] Configuration confirmed; restarting");
        return NetworkState::RestartRequired;
    }

    if (_portalAttempted)
    {
        // A failed save can leave the station trying to connect in the
        // background. Stop it to keep the setup AP usable.
        WiFi.setAutoReconnect(false);
        WiFi.disconnect(false, false);
        Serial.println("[WiFi] Connection failed; setup portal remains available");
    }
    return NetworkState::Provisioning;
}

NetworkState BeaconNetworkManager::updateStation()
{
    const uint32_t now = millis();
    if (WiFi.status() == WL_CONNECTED)
    {
        if (!_wasConnected)
        {
            Serial.print("[WiFi] Connected. IP: ");
            Serial.println(WiFi.localIP());
            Serial.printf("[WiFi] RSSI: %d dBm\n", WiFi.RSSI());
        }
        _wasConnected = true;
        _connecting = _retryPending = false;
        return NetworkState::Connected;
    }

    if (_wasConnected)
    {
        Serial.println("[WiFi] Connection lost; reconnecting without setup AP");
        _wasConnected = false;
    }
    if (_connecting)
    {
        if (now - _attemptStartedAt < _connectTimeoutMs)
            return NetworkState::Connecting;
        WiFi.disconnect(false, false);
        _connecting = false;
        _retryPending = true;
        _failedAt = millis();
        Serial.println("[WiFi] Connection timeout; will retry");
        return NetworkState::Disconnected;
    }
    if (_retryPending && now - _failedAt < _retryIntervalMs)
        return NetworkState::Disconnected;

    Serial.println("[WiFi] Connecting using stored credentials");
    WiFi.begin();
    _attemptStartedAt = millis();
    _connecting = true;
    _retryPending = false;
    return NetworkState::Connecting;
}

NetworkState BeaconNetworkManager::update()
{
    return _configured ? updateStation() : updatePortal();
}

bool BeaconNetworkManager::reset()
{
    if (!openPreferences())
        return false;
    if (_portal.getConfigPortalActive())
        _portal.stopConfigPortal();

    // Clear the confirmation flag before erasing driver credentials.
    // A power loss between these operations still leads to provisioning.
    if (_preferences.putBool(NVS_CONFIRMED, false) != 1)
        return false;
    if (!clearStationCredentials())
        return false;

    Serial.println("[WiFi] Wi-Fi configuration cleared");
    return true;
}
