#pragma once
/**
 * @file esp32_wifi_hal.h
 * @brief ESP32-S3 concrete Wi-Fi HAL + protected local SoftAP setup portal.
 */

#include "wifi_manager.h"

#if defined(ARDUINO)
#include <WebServer.h>
#include <WiFi.h>

namespace mscb {
namespace gateway {

class Esp32WifiHal final : public IWifiHal {
public:
    Esp32WifiHal(IGatewayStorage& storage, const char* defaultSetupPin);

    bool beginStation(const char* ssid, const char* password) override;
    void disconnectStation() override;
    WifiHalStatus pollStatus() override;
    int32_t getRssiDbm() const override;
    bool getIpAddress(char* outIp, size_t maxLen) const override;

    bool startSetupPortal(const char* apSsid, const char* apPass) override;
    void stopSetupPortal() override;

    // Must be called from loop() when setup portal is active; returns true if new creds submitted
    bool handlePortalTick(WifiCredentials& outSubmittedCreds);

    // Non-blocking NTP time sync helper for TLS certificate validation
    void ensureNtpStarted();
    bool isSystemTimeValid() const;

private:
    IGatewayStorage& storage_;
    char setupPin_[32] = {0};
    WebServer server_{80};
    bool portalRunning_ = false;
    bool credsSubmitted_ = false;
    bool ntpStarted_ = false;
    WifiCredentials submittedCreds_;
};

} // namespace gateway
} // namespace mscb
#endif
