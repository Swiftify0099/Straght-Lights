#include "gateway_storage.h"
#include "security/crypto_backend.h"
#include <string.h>

namespace mscb {
namespace gateway {

void WifiCredentials::wipe() {
    mscb::security::secureZero(ssid, sizeof(ssid));
    mscb::security::secureZero(password, sizeof(password));
    valid = false;
}

} // namespace gateway
} // namespace mscb

#if defined(ARDUINO)
#include <stdio.h>

namespace mscb {
namespace gateway {

bool NvsGatewayStorage::begin() {
    return prefs_.begin("mscb_gw", false);
}

bool NvsGatewayStorage::incrementAndGetBootEpoch(uint32_t& outEpoch) {
    uint32_t current = prefs_.getULong("boot_ep", 0U);
    if (current == 0xFFFFFFFFUL) {
        return false;
    }
    const uint32_t next = current + 1U;
    if (prefs_.putULong("boot_ep", next) != sizeof(uint32_t)) {
        return false;
    }
    outEpoch = next;
    return true;
}

bool NvsGatewayStorage::getPeerMinEpoch(uint16_t peerId, uint32_t& outEpoch) {
    char key[16];
    snprintf(key, sizeof(key), "pe_%04X", static_cast<unsigned>(peerId));
    outEpoch = prefs_.getULong(key, 0U);
    return true;
}

bool NvsGatewayStorage::setPeerMinEpoch(uint16_t peerId, uint32_t epoch) {
    char key[16];
    snprintf(key, sizeof(key), "pe_%04X", static_cast<unsigned>(peerId));
    return prefs_.putULong(key, epoch) == sizeof(uint32_t);
}

bool NvsGatewayStorage::loadActiveWifi(WifiCredentials& outCreds) {
    outCreds.wipe();
    String s = prefs_.getString("w_ssid", "");
    String p = prefs_.getString("w_pass", "");
    if (s.length() == 0 || s.length() > 32 || p.length() > 64) {
        return false;
    }
    memcpy(outCreds.ssid, s.c_str(), s.length());
    outCreds.ssid[s.length()] = '\0';
    memcpy(outCreds.password, p.c_str(), p.length());
    outCreds.password[p.length()] = '\0';
    outCreds.valid = true;
    return true;
}

bool NvsGatewayStorage::saveActiveWifi(const WifiCredentials& creds) {
    if (!creds.valid || creds.ssid[0] == '\0') {
        return false;
    }
    size_t ok1 = prefs_.putString("w_ssid", creds.ssid);
    size_t ok2 = prefs_.putString("w_pass", creds.password);
    return (ok1 > 0) && (ok2 == strlen(creds.password) || strlen(creds.password) == 0);
}

bool NvsGatewayStorage::loadPendingWifi(WifiCredentials& outCreds) {
    outCreds.wipe();
    if (!prefs_.getBool("w_p_flag", false)) {
        return false;
    }
    String s = prefs_.getString("w_p_ssid", "");
    String p = prefs_.getString("w_p_pass", "");
    if (s.length() == 0 || s.length() > 32 || p.length() > 64) {
        return false;
    }
    memcpy(outCreds.ssid, s.c_str(), s.length());
    outCreds.ssid[s.length()] = '\0';
    memcpy(outCreds.password, p.c_str(), p.length());
    outCreds.password[p.length()] = '\0';
    outCreds.valid = true;
    return true;
}

bool NvsGatewayStorage::savePendingWifi(const WifiCredentials& creds) {
    if (!creds.valid || creds.ssid[0] == '\0') {
        return false;
    }
    prefs_.putString("w_p_ssid", creds.ssid);
    prefs_.putString("w_p_pass", creds.password);
    return prefs_.putBool("w_p_flag", true) > 0;
}

bool NvsGatewayStorage::clearPendingWifi() {
    prefs_.putBool("w_p_flag", false);
    prefs_.remove("w_p_ssid");
    prefs_.remove("w_p_pass");
    return true;
}

bool NvsGatewayStorage::loadSetupPin(char* outPin, size_t maxLen) {
    if (!outPin || maxLen < 2) {
        return false;
    }
    String pin = prefs_.getString("setup_pin", "");
    if (pin.length() == 0 || pin.length() >= maxLen) {
        return false;
    }
    memcpy(outPin, pin.c_str(), pin.length() + 1);
    return true;
}

} // namespace gateway
} // namespace mscb
#endif
