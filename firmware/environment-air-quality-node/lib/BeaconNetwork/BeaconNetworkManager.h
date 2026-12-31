#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <functional>

enum class NetworkState
{
    Provisioning,
    Connecting,
    Connected,
    Disconnected,
    RestartRequired,
    Error
};

// All methods must be called from the same worker task.
class BeaconNetworkManager
{
public:
    BeaconNetworkManager(const char* apPrefix, const char* apPassword,
                   uint32_t connectTimeoutMs, uint32_t retryIntervalMs);
    bool begin(std::function<void()> onPortalConnect);
    NetworkState update();
    bool reset();

private:
    WiFiManager _portal;
    Preferences _preferences;
    String _apName;
    const char* _apPassword;
    uint32_t _connectTimeoutMs;
    uint32_t _retryIntervalMs;
    bool _preferencesOpen = false;
    bool _apNameFinalized = false;
    bool _configured = false;
    bool _connecting = false;
    bool _retryPending = false;
    bool _wasConnected = false;
    bool _portalAttempted = false;
    uint32_t _attemptStartedAt = 0;
    uint32_t _failedAt = 0;
    std::function<void()> _onPortalConnect;

    bool openPreferences();
    bool initializeStation();
    bool clearStationCredentials();
    bool hasStationCredentials();
    bool startPortal();
    void configurePortal();
    NetworkState updatePortal();
    NetworkState updateStation();
};
