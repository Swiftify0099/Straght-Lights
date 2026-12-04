#include "esp32_wifi_hal.h"

#if defined(ARDUINO)
#include "security/crypto_backend.h"
#include <string.h>
#include <time.h>

namespace mscb {
namespace gateway {

namespace {
static volatile wl_status_t gLastStaStatus = WL_IDLE_STATUS;
static volatile uint8_t gLastDisconnectReason = 0;

void onWifiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
        gLastDisconnectReason = info.wifi_sta_disconnected.reason;
    } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
        gLastDisconnectReason = 0;
    }
}
} // namespace

Esp32WifiHal::Esp32WifiHal(IGatewayStorage& storage, const char* defaultSetupPin)
    : storage_(storage) {
    if (defaultSetupPin) {
        size_t len = strlen(defaultSetupPin);
        if (len >= sizeof(setupPin_)) {
            len = sizeof(setupPin_) - 1;
        }
        memcpy(setupPin_, defaultSetupPin, len);
        setupPin_[len] = '\0';
    }
    WiFi.onEvent(onWifiEvent);
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
}

bool Esp32WifiHal::beginStation(const char* ssid, const char* password) {
    if (!ssid || ssid[0] == '\0') {
        return false;
    }
    gLastDisconnectReason = 0;
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false);
    WiFi.begin(ssid, password);
    return true;
}

void Esp32WifiHal::disconnectStation() {
    WiFi.disconnect(false);
}

WifiHalStatus Esp32WifiHal::pollStatus() {
    wl_status_t st = WiFi.status();
    gLastStaStatus = st;
    if (st == WL_CONNECTED) {
        if (WiFi.localIP() == IPAddress(0, 0, 0, 0)) {
            return WifiHalStatus::kConnecting;
        }
        return WifiHalStatus::kConnected;
    }
    if (st == WL_NO_SSID_AVAIL) {
        return WifiHalStatus::kSsidNotFound;
    }
    if (st == WL_CONNECT_FAILED) {
        return WifiHalStatus::kAuthFailed;
    }
    // Check explicit auth failure disconnect reasons (e.g., 15=4WAY_HANDSHAKE_TIMEOUT, 202=AUTH_FAIL)
    if (gLastDisconnectReason == 15 || gLastDisconnectReason == 202 || gLastDisconnectReason == 204) {
        return WifiHalStatus::kAuthFailed;
    }
    if (gLastDisconnectReason == 201) {
        return WifiHalStatus::kSsidNotFound;
    }
    if (st == WL_DISCONNECTED) {
        return WifiHalStatus::kDisconnected;
    }
    return WifiHalStatus::kConnecting;
}

int32_t Esp32WifiHal::getRssiDbm() const {
    if (WiFi.status() != WL_CONNECTED) {
        return 0;
    }
    return WiFi.RSSI();
}

bool Esp32WifiHal::getIpAddress(char* outIp, size_t maxLen) const {
    if (!outIp || maxLen == 0) {
        return false;
    }
    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }
    IPAddress localIp = WiFi.localIP();
    if (localIp == IPAddress(0, 0, 0, 0)) {
        return false;
    }
    String ip = localIp.toString();
    if (ip.length() >= maxLen) {
        return false;
    }
    memcpy(outIp, ip.c_str(), ip.length() + 1);
    return true;
}

bool Esp32WifiHal::startSetupPortal(const char* apSsid, const char* apPass) {
    if (!apSsid || !apPass || strlen(apPass) < 8) {
        return false;
    }
    char pinBuf[32] = {0};
    if (storage_.loadSetupPin(pinBuf, sizeof(pinBuf))) {
        memcpy(setupPin_, pinBuf, sizeof(setupPin_));
    }
    mscb::security::secureZero(pinBuf, sizeof(pinBuf));

    WiFi.mode(WIFI_AP);
    if (!WiFi.softAP(apSsid, apPass)) {
        return false;
    }

    server_.on("/", HTTP_GET, [this]() {
        server_.send(200, "text/html",
            "<!DOCTYPE html><html><head><meta charset='utf-8'>"
            "<title>MSCB Gateway Setup</title></head><body>"
            "<h2>MSCB Smart Pole Gateway — Protected Wi-Fi Setup</h2>"
            "<form method='POST' action='/provision'>"
            "Setup PIN: <input type='password' name='pin' required><br><br>"
            "Wi-Fi SSID: <input type='text' name='ssid' maxlength='32' required><br><br>"
            "Wi-Fi Password: <input type='password' name='pass' maxlength='63'><br><br>"
            "<button type='submit'>Save & Connect</button>"
            "</form></body></html>");
    });

    server_.on("/provision", HTTP_POST, [this]() {
        String pin = server_.arg("pin");
        String ssid = server_.arg("ssid");
        String pass = server_.arg("pass");

        if (setupPin_[0] == '\0' || !mscb::security::constantTimeEqual(
                reinterpret_cast<const uint8_t*>(pin.c_str()),
                reinterpret_cast<const uint8_t*>(setupPin_),
                strlen(setupPin_)) ||
            pin.length() != strlen(setupPin_)) {
            server_.send(403, "text/plain", "Forbidden: invalid setup PIN");
            return;
        }

        char reason[64] = {0};
        if (!WifiManager::validateCredentials(ssid.c_str(), pass.c_str(), reason, sizeof(reason))) {
            server_.send(400, "text/plain", reason);
            return;
        }

        submittedCreds_.wipe();
        memcpy(submittedCreds_.ssid, ssid.c_str(), ssid.length());
        submittedCreds_.ssid[ssid.length()] = '\0';
        memcpy(submittedCreds_.password, pass.c_str(), pass.length());
        submittedCreds_.password[pass.length()] = '\0';
        submittedCreds_.valid = true;
        credsSubmitted_ = true;

        server_.send(200, "text/plain", "Credentials accepted. Gateway is connecting...");
    });

    server_.begin();
    portalRunning_ = true;
    return true;
}

void Esp32WifiHal::stopSetupPortal() {
    if (portalRunning_) {
        server_.stop();
        WiFi.softAPdisconnect(true);
        portalRunning_ = false;
    }
    submittedCreds_.wipe();
    credsSubmitted_ = false;
}

bool Esp32WifiHal::handlePortalTick(WifiCredentials& outSubmittedCreds) {
    if (!portalRunning_) {
        return false;
    }
    server_.handleClient();
    if (credsSubmitted_) {
        outSubmittedCreds = submittedCreds_;
        submittedCreds_.wipe();
        credsSubmitted_ = false;
        return true;
    }
    return false;
}

void Esp32WifiHal::ensureNtpStarted() {
    if (!ntpStarted_ && WiFi.status() == WL_CONNECTED) {
        configTime(0, 0, "pool.ntp.org", "time.google.com", "time.nist.gov");
        ntpStarted_ = true;
    }
}

bool Esp32WifiHal::isSystemTimeValid() const {
    time_t now = time(nullptr);
    // Any time after 2024-01-01 UTC (1704067200) proves NTP synced for TLS certs
    return now >= 1704067200L;
}

} // namespace gateway
} // namespace mscb
#endif
