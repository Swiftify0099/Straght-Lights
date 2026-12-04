#pragma once
/**
 * @file gateway_storage.h
 * @brief Persistent storage abstraction for Gateway Wi-Fi credentials,
 *        pending rollback state, monotonic boot epoch, and peer replay epoch.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

namespace mscb {
namespace gateway {

static constexpr size_t kMaxRegisteredAdminChats = 8U;

struct RegisteredAdminChat {
    int64_t userId = 0;
    int64_t chatId = 0;
    int32_t lastMenuMessageId = 0;
};

enum class OnlineNotifyDeliveryStatus : uint8_t {
    kNone = 0,
    kPending,
    kDelivered,
    kWaitingForAdminStart,
    kFailed,
    kUnknown
};

struct TelegramNotificationState {
    uint32_t onlineSessionSeq = 0;
    uint32_t lastNotifiedSessionSeq = 0;
    OnlineNotifyDeliveryStatus lastDeliveryStatus = OnlineNotifyDeliveryStatus::kNone;
    bool hasPendingOutage = false;
    uint32_t offlineSinceUtcSec = 0;
    char outageReason[48] = {0};
    uint8_t adminCount = 0;
    RegisteredAdminChat admins[kMaxRegisteredAdminChats]{};
};

struct WifiCredentials {
    char ssid[33] = {0};     // Max IEEE 802.11 SSID = 32 bytes + NUL
    char password[65] = {0}; // Max WPA2 passphrase = 64 bytes + NUL
    bool valid = false;

    void wipe();
};

class IGatewayStorage {
public:
    virtual ~IGatewayStorage() = default;

    virtual bool begin() = 0;

    // Monotonic LoRa boot epoch (incremented and saved at boot BEFORE TX)
    virtual bool incrementAndGetBootEpoch(uint32_t& outEpoch) = 0;
    virtual bool getPeerMinEpoch(uint16_t peerId, uint32_t& outEpoch) = 0;
    virtual bool setPeerMinEpoch(uint16_t peerId, uint32_t epoch) = 0;

    // Active Wi-Fi credentials
    virtual bool loadActiveWifi(WifiCredentials& outCreds) = 0;
    virtual bool saveActiveWifi(const WifiCredentials& creds) = 0;

    // Pending Wi-Fi credentials (used for safe replacement & rollback)
    virtual bool loadPendingWifi(WifiCredentials& outCreds) = 0;
    virtual bool savePendingWifi(const WifiCredentials& creds) = 0;
    virtual bool clearPendingWifi() = 0;

    // Setup portal PIN hash/value (optional override)
    virtual bool loadSetupPin(char* outPin, size_t maxLen) = 0;

    // Registered private admin chats & online notification session state
    virtual bool loadTelegramState(TelegramNotificationState& outState) = 0;
    virtual bool saveTelegramState(const TelegramNotificationState& state) = 0;
};

} // namespace gateway
} // namespace mscb

#if defined(ARDUINO)
#include <Preferences.h>

namespace mscb {
namespace gateway {

class NvsGatewayStorage final : public IGatewayStorage {
public:
    bool begin() override;
    bool incrementAndGetBootEpoch(uint32_t& outEpoch) override;
    bool getPeerMinEpoch(uint16_t peerId, uint32_t& outEpoch) override;
    bool setPeerMinEpoch(uint16_t peerId, uint32_t epoch) override;
    bool loadActiveWifi(WifiCredentials& outCreds) override;
    bool saveActiveWifi(const WifiCredentials& creds) override;
    bool loadPendingWifi(WifiCredentials& outCreds) override;
    bool savePendingWifi(const WifiCredentials& creds) override;
    bool clearPendingWifi() override;
    bool loadSetupPin(char* outPin, size_t maxLen) override;
    bool loadTelegramState(TelegramNotificationState& outState) override;
    bool saveTelegramState(const TelegramNotificationState& state) override;

private:
    Preferences prefs_;
};

} // namespace gateway
} // namespace mscb
#endif
