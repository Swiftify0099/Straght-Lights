#pragma once
/**
 * @file wifi_manager.h
 * @brief Non-blocking Wi-Fi state machine with timeout, disconnect recovery,
 *        safe pending credential replacement + rollback, and protected local setup AP.
 */

#include "storage/gateway_storage.h"
#include <stdint.h>
#include <stdbool.h>

namespace mscb {
namespace gateway {

enum class WifiState : uint8_t {
    kUninitialized = 0,
    kUnprovisionedPortal,
    kConnecting,
    kConnected,
    kVerifyingPending,
    kDisconnectedBackoff
};

enum class WifiHalStatus : uint8_t {
    kIdle = 0,
    kConnecting,
    kConnected,
    kAuthFailed,
    kSsidNotFound,
    kDisconnected
};

enum class PendingCommitResult : uint8_t {
    kNone = 0,
    kInProgress,
    kCommitted,
    kRolledBack
};

class IWifiHal {
public:
    virtual ~IWifiHal() = default;

    virtual bool beginStation(const char* ssid, const char* password) = 0;
    virtual void disconnectStation() = 0;
    virtual WifiHalStatus pollStatus() = 0;
    virtual int32_t getRssiDbm() const = 0;
    virtual bool getIpAddress(char* outIp, size_t maxLen) const = 0;

    // Protected local setup AP for initial provisioning
    virtual bool startSetupPortal(const char* apSsid, const char* apPass) = 0;
    virtual void stopSetupPortal() = 0;
};

struct WifiStatusSnapshot {
    WifiState state = WifiState::kUninitialized;
    char ssid[33] = {0};
    int32_t rssiDbm = 0;
    char ipAddress[20] = {0};
    char lastError[64] = {0};
    uint32_t reconnectCount = 0;
    bool setupPortalActive = false;
    bool pendingVerificationActive = false;
};

class WifiManager {
public:
    WifiManager(IWifiHal& hal, IGatewayStorage& storage);
    ~WifiManager();

    bool begin(uint32_t nowMs, const char* fallbackSsid, const char* fallbackPass,
               const char* setupApSsid, const char* setupApPass);

    // Non-blocking tick driven from main loop
    void update(uint32_t nowMs);

    // Validate SSID/password rules (WPA2: empty or 8..63 chars; SSID 1..32 chars)
    static bool validateCredentials(const char* ssid, const char* password, char* outReason, size_t reasonLen);

    // Begin safe replacement flow: keeps active creds as rollback backup
    bool beginPendingReplacement(const char* newSsid, const char* newPass, uint32_t nowMs,
                                 char* outErr, size_t errLen);

    // Called by app/Telegram layer once Internet + Telegram getMe succeeded under pending Wi-Fi
    void notifyPendingVerificationResult(bool internetAndTelegramOk, const char* reason, uint32_t nowMs);

    PendingCommitResult consumePendingResult(char* outMessage, size_t msgLen);

    bool isConnected() const {
        return state_ == WifiState::kConnected ||
               (state_ == WifiState::kVerifyingPending && halConnectedInPending_);
    }
    bool isVerifyingPending() const { return state_ == WifiState::kVerifyingPending; }
    bool isSetupPortalActive() const { return setupPortalActive_; }

    WifiStatusSnapshot snapshot() const;
    static const char* stateToStr(WifiState s);

private:
    void startConnectAttempt(const WifiCredentials& creds, uint32_t nowMs, bool isPending);
    void rollbackToPrevious(const char* reason, uint32_t nowMs);
    void setLastError(const char* msg);

    IWifiHal& hal_;
    IGatewayStorage& storage_;

    WifiState state_ = WifiState::kUninitialized;
    WifiCredentials activeCreds_;
    WifiCredentials pendingCreds_;
    WifiCredentials rollbackBackup_;
    bool hasActive_ = false;
    bool hasBackup_ = false;
    bool setupPortalActive_ = false;
    bool halConnectedInPending_ = false;

    char setupApSsid_[33] = {0};
    char setupApPass_[65] = {0};

    uint32_t attemptStartMs_ = 0;
    uint32_t lastDisconnectMs_ = 0;
    uint32_t reconnectCount_ = 0;
    char lastError_[64] = {0};

    PendingCommitResult lastPendingResult_ = PendingCommitResult::kNone;
    char pendingResultMsg_[96] = {0};
};

} // namespace gateway
} // namespace mscb
