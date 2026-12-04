#include "wifi_manager.h"
#include "config/build_config.h"
#include "diagnostics/gateway_diagnostics.h"
#include "security/crypto_backend.h"
#include <stdio.h>
#include <string.h>

namespace mscb {
namespace gateway {

namespace {

void safeCopy(char* dst, size_t dstLen, const char* src) {
    if (!dst || dstLen == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dstLen) {
        len = dstLen - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

bool isPlaceholderValue(const char* val) {
    if (!val || val[0] == '\0') {
        return true;
    }
    return strncmp(val, "REPLACE_WITH_", 13) == 0;
}

} // namespace

WifiManager::WifiManager(IWifiHal& hal, IGatewayStorage& storage)
    : hal_(hal), storage_(storage) {
    safeCopy(lastError_, sizeof(lastError_), "NONE");
}

WifiManager::~WifiManager() {
    activeCreds_.wipe();
    pendingCreds_.wipe();
    rollbackBackup_.wipe();
    mscb::security::secureZero(setupApPass_, sizeof(setupApPass_));
}

bool WifiManager::validateCredentials(const char* ssid, const char* password,
                                      char* outReason, size_t reasonLen) {
    if (!ssid || ssid[0] == '\0') {
        safeCopy(outReason, reasonLen, "SSID cannot be empty");
        return false;
    }
    const size_t ssidLen = strlen(ssid);
    if (ssidLen > 32U) {
        safeCopy(outReason, reasonLen, "SSID exceeds 32 bytes");
        return false;
    }
    if (!password) {
        safeCopy(outReason, reasonLen, "Password pointer null");
        return false;
    }
    const size_t passLen = strlen(password);
    if (passLen != 0U && (passLen < 8U || passLen > 63U)) {
        safeCopy(outReason, reasonLen, "WPA2 password must be 8-63 chars (or empty for open)");
        return false;
    }
    safeCopy(outReason, reasonLen, "OK");
    return true;
}

void WifiManager::setLastError(const char* msg) {
    // Never include credentials in error messages
    safeCopy(lastError_, sizeof(lastError_), msg ? msg : "UNKNOWN");
}

bool WifiManager::begin(uint32_t nowMs, const char* fallbackSsid, const char* fallbackPass,
                        const char* setupApSsid, const char* setupApPass) {
    safeCopy(setupApSsid_, sizeof(setupApSsid_), setupApSsid ? setupApSsid : "MSCB-GW-SETUP");
    safeCopy(setupApPass_, sizeof(setupApPass_), setupApPass ? setupApPass : "");

    // Recover safely if device rebooted mid-pending check
    storage_.clearPendingWifi();

    if (storage_.loadActiveWifi(activeCreds_) && activeCreds_.valid) {
        hasActive_ = true;
        startConnectAttempt(activeCreds_, nowMs, false);
        return true;
    }

    if (!isPlaceholderValue(fallbackSsid) && fallbackPass != nullptr) {
        char reason[64];
        if (validateCredentials(fallbackSsid, fallbackPass, reason, sizeof(reason))) {
            activeCreds_.wipe();
            safeCopy(activeCreds_.ssid, sizeof(activeCreds_.ssid), fallbackSsid);
            safeCopy(activeCreds_.password, sizeof(activeCreds_.password), fallbackPass);
            activeCreds_.valid = true;
            hasActive_ = true;
            storage_.saveActiveWifi(activeCreds_);
            startConnectAttempt(activeCreds_, nowMs, false);
            return true;
        }
    }

    // No valid Wi-Fi provisioned: start protected local setup portal
    hasActive_ = false;
    state_ = WifiState::kUnprovisionedPortal;
    setLastError("UNPROVISIONED_SETUP_PORTAL");
    if (!isPlaceholderValue(setupApPass_) && strlen(setupApPass_) >= 8U) {
        setupPortalActive_ = hal_.startSetupPortal(setupApSsid_, setupApPass_);
    } else {
        setupPortalActive_ = false;
    }
    return true;
}

void WifiManager::startConnectAttempt(const WifiCredentials& creds, uint32_t nowMs, bool isPending) {
    if (setupPortalActive_) {
        hal_.stopSetupPortal();
        setupPortalActive_ = false;
    }
    halConnectedInPending_ = false;
    attemptStartMs_ = nowMs;
    state_ = isPending ? WifiState::kVerifyingPending : WifiState::kConnecting;
    if (!hal_.beginStation(creds.ssid, creds.password)) {
        if (isPending) {
            rollbackToPrevious("Radio failed to start pending Wi-Fi", nowMs);
        } else {
            state_ = WifiState::kDisconnectedBackoff;
            lastDisconnectMs_ = nowMs;
            setLastError("WIFI_HAL_BEGIN_FAILED");
        }
    }
}

bool WifiManager::beginPendingReplacement(const char* newSsid, const char* newPass, uint32_t nowMs,
                                          char* outErr, size_t errLen) {
    if (state_ == WifiState::kVerifyingPending) {
        safeCopy(outErr, errLen, "A Wi-Fi change verification is already in progress");
        return false;
    }
    char reason[64];
    if (!validateCredentials(newSsid, newPass, reason, sizeof(reason))) {
        safeCopy(outErr, errLen, reason);
        return false;
    }

    pendingCreds_.wipe();
    safeCopy(pendingCreds_.ssid, sizeof(pendingCreds_.ssid), newSsid);
    safeCopy(pendingCreds_.password, sizeof(pendingCreds_.password), newPass);
    pendingCreds_.valid = true;

    if (!storage_.savePendingWifi(pendingCreds_)) {
        pendingCreds_.wipe();
        safeCopy(outErr, errLen, "Failed to persist pending credentials");
        return false;
    }

    rollbackBackup_.wipe();
    if (hasActive_ && activeCreds_.valid) {
        rollbackBackup_ = activeCreds_;
        hasBackup_ = true;
    } else {
        hasBackup_ = false;
    }

    lastPendingResult_ = PendingCommitResult::kInProgress;
    safeCopy(pendingResultMsg_, sizeof(pendingResultMsg_), "Attempting connection with pending Wi-Fi");
    setLastError("VERIFYING_PENDING_WIFI");
    startConnectAttempt(pendingCreds_, nowMs, true);
    safeCopy(outErr, errLen, "OK");
    return true;
}

void WifiManager::rollbackToPrevious(const char* reason, uint32_t nowMs) {
    hal_.disconnectStation();
    storage_.clearPendingWifi();
    pendingCreds_.wipe();
    halConnectedInPending_ = false;

    lastPendingResult_ = PendingCommitResult::kRolledBack;
    snprintf(pendingResultMsg_, sizeof(pendingResultMsg_), "Rolled back: %s",
             reason ? reason : "Verification failed");
    setLastError(reason ? reason : "PENDING_ROLLBACK");

    if (hasBackup_ && rollbackBackup_.valid) {
        activeCreds_ = rollbackBackup_;
        hasActive_ = true;
        storage_.saveActiveWifi(activeCreds_);
        rollbackBackup_.wipe();
        hasBackup_ = false;
        startConnectAttempt(activeCreds_, nowMs, false);
    } else {
        rollbackBackup_.wipe();
        hasBackup_ = false;
        hasActive_ = false;
        state_ = WifiState::kUnprovisionedPortal;
        if (!isPlaceholderValue(setupApPass_) && strlen(setupApPass_) >= 8U) {
            setupPortalActive_ = hal_.startSetupPortal(setupApSsid_, setupApPass_);
        }
    }
}

void WifiManager::notifyPendingVerificationResult(bool internetAndTelegramOk, const char* reason, uint32_t nowMs) {
    if (state_ != WifiState::kVerifyingPending) {
        return;
    }
    if (internetAndTelegramOk && halConnectedInPending_) {
        activeCreds_ = pendingCreds_;
        hasActive_ = true;
        storage_.saveActiveWifi(activeCreds_);
        storage_.clearPendingWifi();
        pendingCreds_.wipe();
        rollbackBackup_.wipe();
        hasBackup_ = false;
        state_ = WifiState::kConnected;
        lastPendingResult_ = PendingCommitResult::kCommitted;
        safeCopy(pendingResultMsg_, sizeof(pendingResultMsg_),
                 "New Wi-Fi verified (Internet + Telegram API OK) and committed.");
        setLastError("NONE");
    } else {
        rollbackToPrevious(reason ? reason : "Telegram/Internet check failed", nowMs);
    }
}

PendingCommitResult WifiManager::consumePendingResult(char* outMessage, size_t msgLen) {
    PendingCommitResult r = lastPendingResult_;
    if (r == PendingCommitResult::kCommitted || r == PendingCommitResult::kRolledBack) {
        safeCopy(outMessage, msgLen, pendingResultMsg_);
        lastPendingResult_ = PendingCommitResult::kNone;
    } else if (outMessage && msgLen > 0) {
        outMessage[0] = '\0';
    }
    return r;
}

void WifiManager::update(uint32_t nowMs) {
    const WifiHalStatus halStatus = hal_.pollStatus();

    switch (state_) {
        case WifiState::kUninitialized:
        case WifiState::kUnprovisionedPortal:
            break;

        case WifiState::kConnecting: {
            if (halStatus == WifiHalStatus::kConnected) {
                state_ = WifiState::kConnected;
                setLastError("NONE");
                logGatewayEvent("GW_NET", "WIFI_CONNECTED", activeCreds_.ssid);
                break;
            }
            if (halStatus == WifiHalStatus::kAuthFailed) {
                hal_.disconnectStation();
                state_ = WifiState::kDisconnectedBackoff;
                lastDisconnectMs_ = nowMs;
                setLastError("WIFI_AUTH_FAILED");
                break;
            }
            if (halStatus == WifiHalStatus::kSsidNotFound) {
                hal_.disconnectStation();
                state_ = WifiState::kDisconnectedBackoff;
                lastDisconnectMs_ = nowMs;
                setLastError("WIFI_SSID_NOT_FOUND");
                break;
            }
            if (static_cast<uint32_t>(nowMs - attemptStartMs_) >= MSCB_WIFI_CONNECT_TIMEOUT_MS) {
                hal_.disconnectStation();
                state_ = WifiState::kDisconnectedBackoff;
                lastDisconnectMs_ = nowMs;
                setLastError("WIFI_CONNECT_TIMEOUT");
            }
            break;
        }

        case WifiState::kConnected: {
            if (halStatus != WifiHalStatus::kConnected) {
                state_ = WifiState::kDisconnectedBackoff;
                lastDisconnectMs_ = nowMs;
                ++reconnectCount_;
                setLastError("WIFI_DISCONNECTED");
                logGatewayEvent("GW_NET", "WIFI_DISCONNECTED", "link_lost");
            }
            break;
        }

        case WifiState::kVerifyingPending: {
            if (halStatus == WifiHalStatus::kConnected) {
                halConnectedInPending_ = true;
            } else if (halStatus == WifiHalStatus::kAuthFailed) {
                rollbackToPrevious("Authentication failed on pending Wi-Fi", nowMs);
                break;
            } else if (halStatus == WifiHalStatus::kSsidNotFound) {
                rollbackToPrevious("Pending SSID not found", nowMs);
                break;
            } else if (halConnectedInPending_ && halStatus == WifiHalStatus::kDisconnected) {
                rollbackToPrevious("Pending Wi-Fi dropped during verification", nowMs);
                break;
            }

            if (static_cast<uint32_t>(nowMs - attemptStartMs_) >= MSCB_WIFI_VERIFY_TIMEOUT_MS) {
                rollbackToPrevious("Pending Wi-Fi verification timeout", nowMs);
            }
            break;
        }

        case WifiState::kDisconnectedBackoff: {
            if (hasActive_ &&
                static_cast<uint32_t>(nowMs - lastDisconnectMs_) >= MSCB_WIFI_RECONNECT_INTERVAL_MS) {
                ++reconnectCount_;
                startConnectAttempt(activeCreds_, nowMs, false);
            }
            break;
        }
    }
}

WifiStatusSnapshot WifiManager::snapshot() const {
    WifiStatusSnapshot s{};
    s.state = state_;
    s.reconnectCount = reconnectCount_;
    s.setupPortalActive = setupPortalActive_;
    s.pendingVerificationActive = (state_ == WifiState::kVerifyingPending);
    safeCopy(s.lastError, sizeof(s.lastError), lastError_);

    if (state_ == WifiState::kVerifyingPending) {
        safeCopy(s.ssid, sizeof(s.ssid), pendingCreds_.ssid);
    } else if (hasActive_) {
        safeCopy(s.ssid, sizeof(s.ssid), activeCreds_.ssid);
    } else {
        safeCopy(s.ssid, sizeof(s.ssid), "UNPROVISIONED");
    }

    if (isConnected()) {
        s.rssiDbm = hal_.getRssiDbm();
        if (!hal_.getIpAddress(s.ipAddress, sizeof(s.ipAddress))) {
            safeCopy(s.ipAddress, sizeof(s.ipAddress), "0.0.0.0");
        }
    } else {
        s.rssiDbm = 0;
        safeCopy(s.ipAddress, sizeof(s.ipAddress), "0.0.0.0");
    }
    return s;
}

const char* WifiManager::stateToStr(WifiState s) {
    switch (s) {
        case WifiState::kUninitialized:       return "UNINITIALIZED";
        case WifiState::kUnprovisionedPortal: return "SETUP_PORTAL";
        case WifiState::kConnecting:          return "CONNECTING";
        case WifiState::kConnected:           return "CONNECTED";
        case WifiState::kVerifyingPending:    return "VERIFYING_PENDING";
        case WifiState::kDisconnectedBackoff: return "DISCONNECTED_RETRY";
        default:                              return "UNKNOWN";
    }
}

} // namespace gateway
} // namespace mscb
