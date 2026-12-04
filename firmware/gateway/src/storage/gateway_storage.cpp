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

namespace {
static constexpr uint32_t kTgStateMagic = 0x4D544731UL;
static constexpr uint16_t kTgStateVersion = 1U;

struct PersistedTgStateV1 {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint32_t onlineSessionSeq;
    uint32_t lastNotifiedSessionSeq;
    uint8_t lastDeliveryStatus;
    uint8_t hasPendingOutage;
    uint8_t adminCount;
    uint8_t pad;
    uint32_t offlineSinceUtcSec;
    char outageReason[48];
    int64_t userIds[kMaxRegisteredAdminChats];
    int64_t chatIds[kMaxRegisteredAdminChats];
    int32_t lastMenuMsgIds[kMaxRegisteredAdminChats];
};
} // namespace

bool NvsGatewayStorage::loadTelegramState(TelegramNotificationState& outState) {
    outState = TelegramNotificationState{};
    const size_t len = prefs_.getBytesLength("tg_state");
    if (len != sizeof(PersistedTgStateV1)) {
        return false;
    }
    PersistedTgStateV1 rec{};
    if (prefs_.getBytes("tg_state", &rec, sizeof(rec)) != sizeof(rec)) {
        return false;
    }
    if (rec.magic != kTgStateMagic || rec.version != kTgStateVersion) {
        return false;
    }
    outState.onlineSessionSeq = rec.onlineSessionSeq;
    outState.lastNotifiedSessionSeq = rec.lastNotifiedSessionSeq;
    outState.lastDeliveryStatus = (rec.lastDeliveryStatus <= static_cast<uint8_t>(OnlineNotifyDeliveryStatus::kUnknown))
        ? static_cast<OnlineNotifyDeliveryStatus>(rec.lastDeliveryStatus)
        : OnlineNotifyDeliveryStatus::kNone;
    outState.hasPendingOutage = (rec.hasPendingOutage != 0U);
    outState.offlineSinceUtcSec = rec.offlineSinceUtcSec;
    memcpy(outState.outageReason, rec.outageReason, sizeof(outState.outageReason));
    outState.outageReason[sizeof(outState.outageReason) - 1] = '\0';

    const uint8_t count = (rec.adminCount <= kMaxRegisteredAdminChats)
        ? rec.adminCount
        : static_cast<uint8_t>(kMaxRegisteredAdminChats);
    outState.adminCount = count;
    for (uint8_t i = 0; i < count; ++i) {
        outState.admins[i].userId = rec.userIds[i];
        outState.admins[i].chatId = rec.chatIds[i];
        outState.admins[i].lastMenuMessageId = rec.lastMenuMsgIds[i];
    }
    return true;
}

bool NvsGatewayStorage::saveTelegramState(const TelegramNotificationState& state) {
    PersistedTgStateV1 rec{};
    rec.magic = kTgStateMagic;
    rec.version = kTgStateVersion;
    rec.onlineSessionSeq = state.onlineSessionSeq;
    rec.lastNotifiedSessionSeq = state.lastNotifiedSessionSeq;
    rec.lastDeliveryStatus = static_cast<uint8_t>(state.lastDeliveryStatus);
    rec.hasPendingOutage = state.hasPendingOutage ? 1U : 0U;
    rec.offlineSinceUtcSec = state.offlineSinceUtcSec;
    memcpy(rec.outageReason, state.outageReason, sizeof(rec.outageReason));
    rec.outageReason[sizeof(rec.outageReason) - 1] = '\0';

    const uint8_t count = (state.adminCount <= kMaxRegisteredAdminChats)
        ? state.adminCount
        : static_cast<uint8_t>(kMaxRegisteredAdminChats);
    rec.adminCount = count;
    for (uint8_t i = 0; i < count; ++i) {
        rec.userIds[i] = state.admins[i].userId;
        rec.chatIds[i] = state.admins[i].chatId;
        rec.lastMenuMsgIds[i] = state.admins[i].lastMenuMessageId;
    }
    return prefs_.putBytes("tg_state", &rec, sizeof(rec)) == sizeof(rec);
}

} // namespace gateway
} // namespace mscb
#endif
