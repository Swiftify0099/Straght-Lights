#include "telegram_bot.h"
#include "config/build_config.h"
#include "diagnostics/gateway_diagnostics.h"
#include "security/crypto_backend.h"
#include <stdio.h>
#include <string.h>

namespace mscb {
namespace gateway {

namespace {
void safeCopyStr(char* dst, size_t dstLen, const char* src) {
    if (!dst || dstLen == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dstLen) {
        len = dstLen - 1U;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}
} // namespace

const TelegramBot::ButtonRoute TelegramBot::kButtonRoutes[] = {
    { tg_cb::kMenuMain,       &TelegramBot::onMenuMain },
    { tg_cb::kMenuLight,      &TelegramBot::onMenuLight },
    { tg_cb::kMenuPole,       &TelegramBot::onMenuPole },
    { tg_cb::kMenuWifi,       &TelegramBot::onMenuWifi },
    { tg_cb::kMenuStatus,     &TelegramBot::onMenuStatus },
    { tg_cb::kMenuHelp,       &TelegramBot::onMenuHelp },
    { tg_cb::kRefreshMain,    &TelegramBot::onRefreshMain },
    { tg_cb::kLightOn,        &TelegramBot::onLightOn },
    { tg_cb::kLightOff,       &TelegramBot::onLightOff },
    { tg_cb::kLightRefresh,   &TelegramBot::onLightRefresh },
    { tg_cb::kPoleStatus,     &TelegramBot::onPoleStatus },
    { tg_cb::kPoleTest,       &TelegramBot::onPoleTest },
    { tg_cb::kPoleRefresh,    &TelegramBot::onPoleRefresh },
    { tg_cb::kWifiStatus,     &TelegramBot::onWifiStatus },
    { tg_cb::kWifiChangeAll,  &TelegramBot::onWifiChangeAll },
    { tg_cb::kWifiChangeSsid, &TelegramBot::onWifiChangeSsid },
    { tg_cb::kWifiChangePass, &TelegramBot::onWifiChangePass },
    { tg_cb::kWifiConfirm,    &TelegramBot::onWifiConfirm },
    { tg_cb::kWifiCancel,     &TelegramBot::onWifiCancel }
};

const size_t TelegramBot::kButtonRouteCount =
    sizeof(TelegramBot::kButtonRoutes) / sizeof(TelegramBot::kButtonRoutes[0]);

void TelegramBot::WifiWizardState::clear() {
    step = WifiWizardStep::kIdle;
    chatId = 0;
    userId = 0;
    keepExistingSsid = false;
    hasPassword = false;
    mscb::security::secureZero(pendingSsid, sizeof(pendingSsid));
    mscb::security::secureZero(pendingPass, sizeof(pendingPass));
}

TelegramBot::TelegramBot(ITelegramTransport& transport,
                         WifiManager& wifi,
                         GatewayLoraManager& lora,
                         const int64_t* adminIds,
                         size_t adminCount,
                         IGatewayStorage* storage)
    : transport_(transport),
      wifi_(wifi),
      lora_(lora),
      adminIds_(adminIds),
      adminCount_(adminCount),
      storage_(storage),
      stabilityPeriodMs_(MSCB_GW_ONLINE_STABILITY_MS) {
    snprintf(lastApiError_, sizeof(lastApiError_), "NOT_VERIFIED");
    snprintf(lastOutageReason_, sizeof(lastOutageReason_), "NONE");
}

TelegramBot::~TelegramBot() {
    wizard_.clear();
}

bool TelegramBot::begin() {
    stateLoaded_ = false;
    ensureStateLoaded();
    return true;
}

void TelegramBot::setHardwareReadyFlags(bool loraReady, bool cryptoReady) {
    loraReady_ = loraReady;
    cryptoReady_ = cryptoReady;
}

void TelegramBot::setStabilityPeriodMs(uint32_t stabilityMs) {
    stabilityPeriodMs_ = stabilityMs;
}

int64_t TelegramBot::registeredAdminChatId(size_t index) const {
    if (index >= registeredAdminCount_) {
        return 0;
    }
    return registeredAdmins_[index].chatId;
}

bool TelegramBot::isRateLimited(uint32_t nowMs) const {
    return retryAfterUntilMs_ != 0U && static_cast<int32_t>(nowMs - retryAfterUntilMs_) < 0;
}

const char* TelegramBot::availabilityStateToStr(GatewayAvailabilityState state) {
    switch (state) {
        case GatewayAvailabilityState::kWifiDisconnected:  return "WIFI_DISCONNECTED";
        case GatewayAvailabilityState::kWifiConnecting:    return "WIFI_CONNECTING";
        case GatewayAvailabilityState::kWifiConnected:     return "WIFI_CONNECTED";
        case GatewayAvailabilityState::kNtpWaiting:        return "NTP_WAITING";
        case GatewayAvailabilityState::kTelegramVerifying: return "TELEGRAM_VERIFYING";
        case GatewayAvailabilityState::kTelegramOnline:    return "TELEGRAM_ONLINE";
        case GatewayAvailabilityState::kTelegramDegraded:  return "TELEGRAM_DEGRADED";
        case GatewayAvailabilityState::kTelegramOffline:   return "TELEGRAM_OFFLINE";
        default:                                           return "UNKNOWN";
    }
}

const char* TelegramBot::notifyStateToStr(OnlineNotifyState state) {
    switch (state) {
        case OnlineNotifyState::kIdle:                 return "IDLE";
        case OnlineNotifyState::kNotificationPending:  return "NOTIFICATION_PENDING";
        case OnlineNotifyState::kNotificationDelivered:return "NOTIFICATION_DELIVERED";
        case OnlineNotifyState::kWaitingForAdminStart: return "WAITING_FOR_ADMIN_START";
        case OnlineNotifyState::kDeliveryFailed:       return "DELIVERY_FAILED";
        case OnlineNotifyState::kDeliveryUnknown:      return "DELIVERY_UNKNOWN";
        default:                                       return "UNKNOWN";
    }
}

bool TelegramBot::hasValidIpAddress(const char* ip) {
    if (!ip || ip[0] == '\0') {
        return false;
    }
    return strcmp(ip, "0.0.0.0") != 0 && strcmp(ip, "255.255.255.255") != 0;
}

bool TelegramBot::isPermanentSendFailure(const TelegramApiResult& res) {
    if (res.httpCode == 400 || res.httpCode == 401 ||
        res.httpCode == 403 || res.httpCode == 404) {
        return true;
    }
    if (strcmp(res.description, "INVALID_KEYBOARD_SPEC") == 0 ||
        strcmp(res.description, "BOT_TOKEN_NOT_CONFIGURED") == 0) {
        return true;
    }
    return false;
}

bool TelegramBot::isAmbiguousSendResult(const TelegramApiResult& res) {
    if (res.ok && res.messageId <= 0) {
        return true;
    }
    if (!res.ok && res.httpCode == 200 &&
        strcmp(res.description, "JSON_PARSE_ERR") == 0) {
        return true;
    }
    if (!res.ok &&
        (res.httpCode == -11 || strstr(res.description, "TIMEOUT") != nullptr)) {
        return true;
    }
    return false;
}

void TelegramBot::ensureStateLoaded() {
    if (stateLoaded_) {
        return;
    }
    stateLoaded_ = true;
    if (!storage_) {
        return;
    }
    TelegramNotificationState st{};
    if (!storage_->loadTelegramState(st)) {
        return;
    }
    onlineSessionSeq_ = st.onlineSessionSeq;
    lastNotifiedSessionSeq_ = st.lastNotifiedSessionSeq;
    hasOutageToReport_ = st.hasPendingOutage;
    offlineSinceUtcSec_ = st.offlineSinceUtcSec;
    safeCopyStr(lastOutageReason_, sizeof(lastOutageReason_),
                st.outageReason[0] != '\0' ? st.outageReason : "NONE");

    registeredAdminCount_ = 0;
    const size_t limit = (st.adminCount <= kMaxRegisteredAdminChats)
        ? st.adminCount
        : kMaxRegisteredAdminChats;
    for (size_t i = 0; i < limit; ++i) {
        if (st.admins[i].userId > 0 && st.admins[i].chatId > 0 &&
            isAuthorizedUser(st.admins[i].userId)) {
            AdminChatEntry& entry = registeredAdmins_[registeredAdminCount_++];
            entry.userId = st.admins[i].userId;
            entry.chatId = st.admins[i].chatId;
            entry.lastMenuMessageId = st.admins[i].lastMenuMessageId;
        }
    }
}

void TelegramBot::saveStateToStorage() {
    if (!storage_) {
        return;
    }
    TelegramNotificationState st{};
    st.onlineSessionSeq = onlineSessionSeq_;
    st.lastNotifiedSessionSeq = lastNotifiedSessionSeq_;
    switch (notifyState_) {
        case OnlineNotifyState::kNotificationPending:
            st.lastDeliveryStatus = OnlineNotifyDeliveryStatus::kPending;
            break;
        case OnlineNotifyState::kNotificationDelivered:
            st.lastDeliveryStatus = OnlineNotifyDeliveryStatus::kDelivered;
            break;
        case OnlineNotifyState::kWaitingForAdminStart:
            st.lastDeliveryStatus = OnlineNotifyDeliveryStatus::kWaitingForAdminStart;
            break;
        case OnlineNotifyState::kDeliveryFailed:
            st.lastDeliveryStatus = OnlineNotifyDeliveryStatus::kFailed;
            break;
        case OnlineNotifyState::kDeliveryUnknown:
            st.lastDeliveryStatus = OnlineNotifyDeliveryStatus::kUnknown;
            break;
        default:
            st.lastDeliveryStatus = OnlineNotifyDeliveryStatus::kNone;
            break;
    }
    st.hasPendingOutage = hasOutageToReport_;
    st.offlineSinceUtcSec = offlineSinceUtcSec_;
    safeCopyStr(st.outageReason, sizeof(st.outageReason), lastOutageReason_);
    st.adminCount = static_cast<uint8_t>(registeredAdminCount_);
    for (size_t i = 0; i < registeredAdminCount_; ++i) {
        st.admins[i].userId = registeredAdmins_[i].userId;
        st.admins[i].chatId = registeredAdmins_[i].chatId;
        st.admins[i].lastMenuMessageId = registeredAdmins_[i].lastMenuMessageId;
    }
    storage_->saveTelegramState(st);
}

bool TelegramBot::isPendingWifiSuppressed() const {
    const WifiStatusSnapshot snap = wifi_.snapshot();
    return (wifi_.isVerifyingPending() || waitingPendingNotify_ || suppressPendingWifiTransition_) &&
           snap.state != WifiState::kDisconnectedBackoff;
}

void TelegramBot::setAvailabilityState(GatewayAvailabilityState nextState, const char* detail) {
    if (availabilityState_ == nextState) {
        return;
    }
    availabilityState_ = nextState;
    switch (nextState) {
        case GatewayAvailabilityState::kTelegramVerifying:
            logGatewayEvent("GW_TG", "TELEGRAM_VERIFYING", detail);
            break;
        case GatewayAvailabilityState::kTelegramOnline:
            logGatewayEvent("GW_TG", "TELEGRAM_ONLINE", detail);
            break;
        case GatewayAvailabilityState::kTelegramDegraded:
            logGatewayEvent("GW_TG", "TELEGRAM_DEGRADED", detail);
            break;
        case GatewayAvailabilityState::kTelegramOffline:
            logGatewayEvent("GW_TG", "TELEGRAM_OFFLINE", detail);
            break;
        default:
            break;
    }
}

void TelegramBot::openOnlineSession(uint32_t nowMs, uint32_t utcEpochSec) {
    if (hasOutageToReport_) {
        if (bootSessionOpened_ || offlineSinceMs_ > 0U) {
            lastOutageDurationSec_ = static_cast<uint32_t>(nowMs - offlineSinceMs_) / 1000UL;
        } else if (offlineSinceUtcSec_ > 0U && utcEpochSec > offlineSinceUtcSec_) {
            lastOutageDurationSec_ = utcEpochSec - offlineSinceUtcSec_;
        } else {
            lastOutageDurationSec_ = 0U;
        }
    } else {
        lastOutageDurationSec_ = 0U;
    }

    currentSessionIsReconnect_ = hasOutageToReport_;
    sessionOnline_ = true;
    bootSessionOpened_ = true;
    ++onlineSessionSeq_;
    ++stats_.onlineSessionsStarted;
    waitingStartLoggedForSession_ = false;

    for (size_t i = 0; i < registeredAdminCount_; ++i) {
        registeredAdmins_[i].deliveryPhase = ChatDeliveryPhase::kPending;
        registeredAdmins_[i].sendAttempts = 0;
        registeredAdmins_[i].nextAttemptMs = nowMs;
    }

    notifyState_ = (registeredAdminCount_ > 0U)
        ? OnlineNotifyState::kNotificationPending
        : OnlineNotifyState::kWaitingForAdminStart;

    logGatewayEvent("GW_NOTIFY", "ONLINE_EVENT_CREATED",
                    currentSessionIsReconnect_ ? "RECONNECT" : "INITIAL");
}

void TelegramBot::closeOnlineSessionIfActive(uint32_t nowMs, uint32_t utcEpochSec, const char* reason) {
    hasCandidateStableStart_ = false;
    if (!sessionOnline_) {
        return;
    }
    sessionOnline_ = false;
    ++stats_.offlineTransitions;
    offlineSinceMs_ = nowMs;
    offlineSinceUtcSec_ = utcEpochSec;
    hasOutageToReport_ = true;
    safeCopyStr(lastOutageReason_, sizeof(lastOutageReason_),
                (reason && reason[0] != '\0') ? reason : "OFFLINE");
    saveStateToStorage();
}

bool TelegramBot::registerAuthorizedAdminChat(int64_t userId, int64_t chatId) {
    if (!isAuthorizedUser(userId) || chatId <= 0) {
        return false;
    }
    for (size_t i = 0; i < registeredAdminCount_; ++i) {
        if (registeredAdmins_[i].userId == userId) {
            if (registeredAdmins_[i].chatId == chatId) {
                return false; // Already persisted with same chatId
            }
            registeredAdmins_[i].chatId = chatId;
            return true;
        }
    }
    if (registeredAdminCount_ >= kMaxRegisteredAdminChats) {
        return false;
    }
    AdminChatEntry& entry = registeredAdmins_[registeredAdminCount_++];
    entry.userId = userId;
    entry.chatId = chatId;
    entry.lastMenuMessageId = 0;
    entry.deliveryPhase = ChatDeliveryPhase::kPending;
    entry.sendAttempts = 0;
    entry.nextAttemptMs = 0;
    return true;
}

void TelegramBot::markChatNotifiedByStart(int64_t chatId, int32_t messageId) {
    bool sessionJustSatisfied = false;
    for (size_t i = 0; i < registeredAdminCount_; ++i) {
        if (registeredAdmins_[i].chatId == chatId) {
            registeredAdmins_[i].lastMenuMessageId = messageId;
            if (sessionOnline_ && registeredAdmins_[i].deliveryPhase != ChatDeliveryPhase::kDelivered) {
                registeredAdmins_[i].deliveryPhase = ChatDeliveryPhase::kDelivered;
                sessionJustSatisfied = true;
            }
        }
    }
    if (sessionOnline_ && sessionJustSatisfied) {
        bool anyPending = false;
        for (size_t i = 0; i < registeredAdminCount_; ++i) {
            if (registeredAdmins_[i].deliveryPhase == ChatDeliveryPhase::kPending) {
                anyPending = true;
                break;
            }
        }
        if (!anyPending) {
            notifyState_ = OnlineNotifyState::kNotificationDelivered;
            lastNotifiedSessionSeq_ = onlineSessionSeq_;
            hasOutageToReport_ = false;
            logGatewayEvent("GW_NOTIFY", "DUPLICATE_SUPPRESSED", "satisfied_by_start");
        }
    }
    saveStateToStorage();
}

void TelegramBot::processOnlineNotifications(uint32_t nowMs, uint32_t utcEpochSec) {
    if (!sessionOnline_ || lastNotifiedSessionSeq_ == onlineSessionSeq_) {
        return;
    }

    if (registeredAdminCount_ == 0U) {
        notifyState_ = OnlineNotifyState::kWaitingForAdminStart;
        if (!waitingStartLoggedForSession_) {
            waitingStartLoggedForSession_ = true;
            logGatewayEvent("GW_NOTIFY", "WAITING_FOR_ADMIN_START",
                            "Authorized admin must open bot in private chat and send /start once.");
        }
        return;
    }

    bool anyPending = false;
    bool anyDelivered = false;
    bool anyUnknown = false;

    for (size_t i = 0; i < registeredAdminCount_; ++i) {
        AdminChatEntry& entry = registeredAdmins_[i];
        if (!isAuthorizedUser(entry.userId) || entry.chatId <= 0) {
            entry.deliveryPhase = ChatDeliveryPhase::kFailed;
            continue;
        }
        if (entry.deliveryPhase == ChatDeliveryPhase::kDelivered) {
            anyDelivered = true;
            continue;
        }
        if (entry.deliveryPhase == ChatDeliveryPhase::kUnknown) {
            anyUnknown = true;
            continue;
        }
        if (entry.deliveryPhase == ChatDeliveryPhase::kFailed) {
            continue;
        }

        if (static_cast<int32_t>(nowMs - entry.nextAttemptMs) < 0) {
            anyPending = true;
            continue;
        }

        // Rate-limit / backoff check before attempting send
        if (isRateLimited(nowMs) ||
            (backoffUntilMs_ != 0U && static_cast<int32_t>(nowMs - backoffUntilMs_) < 0)) {
            anyPending = true;
            continue;
        }

        char msgBuf[1024] = {0};
        TelegramUi::renderOnlineNotificationMenu(
            buildUiContext(nowMs, utcEpochSec),
            currentSessionIsReconnect_,
            lastOutageDurationSec_,
            lastOutageReason_,
            msgBuf,
            sizeof(msgBuf));
        InlineKeyboard kb = TelegramUi::mainMenuKeyboard();

        logGatewayEvent("GW_NOTIFY", "MENU_SEND_ATTEMPT",
                        currentSessionIsReconnect_ ? "RECONNECT" : "ONLINE");
        ++entry.sendAttempts;

        TelegramApiResult sendRes = transport_.sendMessage(entry.chatId, msgBuf, &kb);
        recordApiOutcome(sendRes, nowMs, true);

        if (sendRes.ok && sendRes.messageId > 0) {
            entry.deliveryPhase = ChatDeliveryPhase::kDelivered;
            entry.lastMenuMessageId = sendRes.messageId;
            anyDelivered = true;
            ++stats_.notificationsDelivered;
            logGatewayEvent("GW_NOTIFY", "DELIVERY_CONFIRMED",
                            currentSessionIsReconnect_ ? "RECONNECT" : "ONLINE");
            if (currentSessionIsReconnect_) {
                logGatewayEvent("GW_NOTIFY", "RECONNECT_EVENT_DELIVERED", "main_menu_attached");
            }
        } else if (isAmbiguousSendResult(sendRes)) {
            entry.deliveryPhase = ChatDeliveryPhase::kUnknown;
            anyUnknown = true;
            ++stats_.notificationsUnknown;
            ++stats_.duplicatesSuppressed;
            logGatewayEvent("GW_NOTIFY", "DELIVERY_FAILED", "ambiguous_outcome_delivery_unknown");
            logGatewayEvent("GW_NOTIFY", "DUPLICATE_SUPPRESSED", "ambiguous_send_no_retry");
        } else if (isPermanentSendFailure(sendRes) || entry.sendAttempts >= MSCB_TG_MAX_RETRIES) {
            entry.deliveryPhase = ChatDeliveryPhase::kFailed;
            ++stats_.notificationsFailed;
            logGatewayEvent("GW_NOTIFY", "DELIVERY_FAILED", lastApiError_);
        } else {
            anyPending = true;
            const uint32_t nextWait = (backoffUntilMs_ != 0U && static_cast<int32_t>(backoffUntilMs_ - nowMs) > 0)
                ? static_cast<uint32_t>(backoffUntilMs_ - nowMs)
                : 1500UL;
            entry.nextAttemptMs = nowMs + nextWait;
            logGatewayEvent("GW_NOTIFY", "DELIVERY_FAILED", "transient_will_retry");
        }

        // If the send error caused Telegram offline, stop remaining sends this tick
        if (!botVerified_) {
            for (size_t j = i + 1; j < registeredAdminCount_; ++j) {
                if (registeredAdmins_[j].deliveryPhase == ChatDeliveryPhase::kPending) {
                    anyPending = true;
                }
            }
            break;
        }
    }

    if (anyPending) {
        notifyState_ = OnlineNotifyState::kNotificationPending;
    } else if (anyDelivered) {
        notifyState_ = OnlineNotifyState::kNotificationDelivered;
        lastNotifiedSessionSeq_ = onlineSessionSeq_;
        hasOutageToReport_ = false;
        saveStateToStorage();
    } else if (anyUnknown) {
        notifyState_ = OnlineNotifyState::kDeliveryUnknown;
        lastNotifiedSessionSeq_ = onlineSessionSeq_;
        saveStateToStorage();
    } else {
        notifyState_ = OnlineNotifyState::kDeliveryFailed;
        lastNotifiedSessionSeq_ = onlineSessionSeq_;
        saveStateToStorage();
    }
}

size_t TelegramBot::registeredButtonCount() {
    return kButtonRouteCount;
}

const char* TelegramBot::registeredButtonId(size_t index) {
    if (index >= kButtonRouteCount) {
        return nullptr;
    }
    return kButtonRoutes[index].callbackData;
}

bool TelegramBot::isAuthorizedUser(int64_t userId) const {
    if (userId <= 0 || !adminIds_ || adminCount_ == 0) {
        return false;
    }
    for (size_t i = 0; i < adminCount_; ++i) {
        if (adminIds_[i] == userId && adminIds_[i] > 0) {
            return true;
        }
    }
    return false;
}

void TelegramBot::recordApiOutcome(const TelegramApiResult& res, uint32_t nowMs, bool isChatTargetedCall) {
    if (res.ok) {
        consecutiveErrors_ = 0;
        lastApiSuccessMs_ = nowMs;
        snprintf(lastApiError_, sizeof(lastApiError_), "NONE");
        if (availabilityState_ == GatewayAvailabilityState::kTelegramDegraded && botVerified_) {
            setAvailabilityState(GatewayAvailabilityState::kTelegramOnline, "api_recovered");
        }
        return;
    }

    ++stats_.apiErrors;
    lastApiFailureMs_ = nowMs;
    if (res.httpCode == 429 || res.retryAfterSec > 0) {
        ++stats_.rateLimitHits;
        uint32_t waitSec = res.retryAfterSec > 0 ? res.retryAfterSec : 5U;
        if (waitSec > 60U) {
            waitSec = 60U;
        }
        retryAfterUntilMs_ = nowMs + (waitSec * 1000UL);
        snprintf(lastApiError_, sizeof(lastApiError_), "RATE_LIMITED_%lus",
                 static_cast<unsigned long>(waitSec));
        return;
    }

    if (res.description[0] != '\0') {
        safeCopyStr(lastApiError_, sizeof(lastApiError_), res.description);
    } else {
        snprintf(lastApiError_, sizeof(lastApiError_), "HTTP_%d", res.httpCode);
    }

    // Per-chat permanent errors (e.g., 403 bot blocked or 400 bad chat/edit) do not mean Telegram API is down
    if (isChatTargetedCall && (res.httpCode == 400 || res.httpCode == 403)) {
        return;
    }

    if (consecutiveErrors_ < MSCB_TG_MAX_RETRIES) {
        ++consecutiveErrors_;
    }
    const uint32_t backoffMs = 1500UL * (1UL << (consecutiveErrors_ - 1U));
    backoffUntilMs_ = nowMs + backoffMs;

    if (res.httpCode == 401 || res.httpCode == 404 ||
        consecutiveErrors_ >= MSCB_TG_MAX_RETRIES) {
        botVerified_ = false;
        hasCandidateStableStart_ = false;
        setAvailabilityState(GatewayAvailabilityState::kTelegramOffline, lastApiError_);
        if (!isPendingWifiSuppressed()) {
            closeOnlineSessionIfActive(nowMs, lastKnownUtcSec_, lastApiError_);
        }
    } else if (availabilityState_ == GatewayAvailabilityState::kTelegramOnline ||
               availabilityState_ == GatewayAvailabilityState::kTelegramVerifying) {
        setAvailabilityState(GatewayAvailabilityState::kTelegramDegraded, lastApiError_);
    }
}

bool TelegramBot::verifyBotNow(uint32_t nowMs) {
    ensureStateLoaded();
    TelegramBotIdentity id{};
    TelegramApiResult res = transport_.getMe(id);
    if (res.ok && id.ok && id.isBot && id.username[0] != '\0') {
        identity_ = id;
        botVerified_ = true;
        if (!hasCandidateStableStart_) {
            candidateOnlineSinceMs_ = nowMs;
            hasCandidateStableStart_ = true;
        }
        recordApiOutcome(res, nowMs, false);
        return true;
    }
    botVerified_ = false;
    identity_ = TelegramBotIdentity{};
    hasCandidateStableStart_ = false;
    if (res.ok && (!id.ok || !id.isBot)) {
        res.ok = false;
        snprintf(res.description, sizeof(res.description), "INVALID_GETME_IDENTITY");
    }
    recordApiOutcome(res, nowMs, false);
    if (res.httpCode != 429 && res.retryAfterSec == 0) {
        setAvailabilityState(GatewayAvailabilityState::kTelegramOffline, lastApiError_);
        if (!isPendingWifiSuppressed()) {
            closeOnlineSessionIfActive(nowMs, lastKnownUtcSec_, lastApiError_);
        }
    }
    return false;
}

TelegramApiResult TelegramBot::callSendOrEdit(int64_t chatId, int32_t messageId,
                                              const char* text, const InlineKeyboard* kb,
                                              uint32_t nowMs) {
    if (kb && !kb->validateAll()) {
        TelegramApiResult err{};
        err.ok = false;
        snprintf(err.description, sizeof(err.description), "INVALID_KEYBOARD_SPEC");
        return err;
    }
    TelegramApiResult res{};
    if (messageId > 0) {
        res = transport_.editMessageText(chatId, messageId, text, kb);
        // If Telegram returns "message is not modified", treat as benign ok
        if (!res.ok && strstr(res.description, "not modified") != nullptr) {
            res.ok = true;
        }
        if (!res.ok && res.httpCode == 400 && strstr(res.description, "to edit") != nullptr) {
            res = transport_.sendMessage(chatId, text, kb);
        }
    } else {
        res = transport_.sendMessage(chatId, text, kb);
    }
    recordApiOutcome(res, nowMs, true);
    return res;
}

void TelegramBot::update(uint32_t nowMs, uint32_t utcEpochSec, bool systemTimeValid) {
    ensureStateLoaded();
    lastKnownUtcSec_ = utcEpochSec;

    const WifiStatusSnapshot wifiSnap = wifi_.snapshot();
    const bool wifiConnected = wifi_.isConnected();
    const bool validIp = hasValidIpAddress(wifiSnap.ipAddress);

    if (!wifiConnected || !validIp) {
        botVerified_ = false;
        hasCandidateStableStart_ = false;
        const char* reason = wifiConnected ? "NO_VALID_IP"
            : (wifiSnap.lastError[0] != '\0' && strcmp(wifiSnap.lastError, "NONE") != 0
               ? wifiSnap.lastError
               : "WIFI_DISCONNECTED");
        safeCopyStr(lastApiError_, sizeof(lastApiError_), wifiConnected ? "NO_VALID_IP" : "WIFI_DISCONNECTED");

        if (!isPendingWifiSuppressed()) {
            closeOnlineSessionIfActive(nowMs, utcEpochSec, reason);
        }
        if (wifiSnap.state == WifiState::kConnecting ||
            wifiSnap.state == WifiState::kVerifyingPending ||
            wifiConnected) {
            setAvailabilityState(GatewayAvailabilityState::kWifiConnecting, reason);
        } else {
            setAvailabilityState(GatewayAvailabilityState::kWifiDisconnected, reason);
        }
        return;
    }

    if (!systemTimeValid) {
        botVerified_ = false;
        hasCandidateStableStart_ = false;
        snprintf(lastApiError_, sizeof(lastApiError_), "NTP_TIME_UNSYNCED");
        if (!isPendingWifiSuppressed()) {
            closeOnlineSessionIfActive(nowMs, utcEpochSec, "NTP_TIME_UNSYNCED");
        }
        setAvailabilityState(GatewayAvailabilityState::kNtpWaiting, "NTP_TIME_UNSYNCED");
        return;
    }

    // Handle pending Wi-Fi verification check against real Telegram getMe!
    if (wifi_.isVerifyingPending()) {
        setAvailabilityState(GatewayAvailabilityState::kTelegramVerifying, "pending_wifi_verify");
        const bool tgOk = verifyBotNow(nowMs);
        wifi_.notifyPendingVerificationResult(
            tgOk, tgOk ? "OK" : lastApiError_, nowMs);
    }

    // Check if pending Wi-Fi commit/rollback notification is ready to send
    if (waitingPendingNotify_ && !wifi_.isVerifyingPending()) {
        char msg[128];
        PendingCommitResult res = wifi_.consumePendingResult(msg, sizeof(msg));
        if (res == PendingCommitResult::kCommitted || res == PendingCommitResult::kRolledBack) {
            if (!botVerified_) {
                verifyBotNow(nowMs);
            }
            if (botVerified_ && pendingNotifyChatId_ != 0) {
                char screen[768];
                TelegramUi::renderWifiSettingsScreen(wifi_.snapshot(), msg, screen, sizeof(screen));
                InlineKeyboard kb = TelegramUi::wifiSettingsKeyboard();
                callSendOrEdit(pendingNotifyChatId_, 0, screen, &kb, nowMs);
            }
            waitingPendingNotify_ = false;
            pendingNotifyChatId_ = 0;
            suppressPendingWifiTransition_ = false;
        }
    }

    if (isRateLimited(nowMs) ||
        (backoffUntilMs_ != 0U && static_cast<int32_t>(nowMs - backoffUntilMs_) < 0)) {
        return;
    }

    if (!botVerified_) {
        setAvailabilityState(GatewayAvailabilityState::kTelegramVerifying, "getMe");
        if (!hasAttemptedInitialVerify_ ||
            static_cast<uint32_t>(nowMs - lastPollMs_) >= MSCB_TG_POLL_INTERVAL_MS) {
            hasAttemptedInitialVerify_ = true;
            lastPollMs_ = nowMs;
            if (!verifyBotNow(nowMs)) {
                return;
            }
        } else {
            return;
        }
    }

    // Check online stability window and open new session once eligible
    if (!sessionOnline_ && consecutiveErrors_ == 0U && !wifi_.isVerifyingPending()) {
        if (!hasCandidateStableStart_) {
            candidateOnlineSinceMs_ = nowMs;
            hasCandidateStableStart_ = true;
        }
        if (static_cast<uint32_t>(nowMs - candidateOnlineSinceMs_) < stabilityPeriodMs_) {
            setAvailabilityState(GatewayAvailabilityState::kTelegramVerifying, "stability_wait");
        } else {
            setAvailabilityState(GatewayAvailabilityState::kTelegramOnline, "verified");
            openOnlineSession(nowMs, utcEpochSec);
        }
    } else if (sessionOnline_ && consecutiveErrors_ == 0U && !wifi_.isVerifyingPending()) {
        setAvailabilityState(GatewayAvailabilityState::kTelegramOnline, "online");
    }

    // Deliver pending automatic online/reconnect menu notifications
    if (sessionOnline_ && botVerified_ && !wifi_.isVerifyingPending() &&
        (availabilityState_ == GatewayAvailabilityState::kTelegramOnline ||
         availabilityState_ == GatewayAvailabilityState::kTelegramDegraded)) {
        processOnlineNotifications(nowMs, utcEpochSec);
        if (!botVerified_) {
            return;
        }
    }

    if (static_cast<uint32_t>(nowMs - lastPollMs_) < MSCB_TG_POLL_INTERVAL_MS) {
        return;
    }
    lastPollMs_ = nowMs;

    static constexpr size_t kMaxBatch = 8;
    TelegramUpdate updates[kMaxBatch]{};
    size_t count = 0;

    TelegramApiResult res = transport_.getUpdates(nextUpdateOffset_, updates, kMaxBatch, count);
    recordApiOutcome(res, nowMs, false);
    if (!res.ok) {
        return;
    }

    for (size_t i = 0; i < count; ++i) {
        if (updates[i].updateId < nextUpdateOffset_) {
            ++stats_.duplicateUpdatesIgnored;
            continue;
        }
        nextUpdateOffset_ = updates[i].updateId + 1;
        handleUpdate(updates[i], nowMs, utcEpochSec);
    }
}

void TelegramBot::handleUpdate(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    ++stats_.updatesProcessed;

    if (!isAuthorizedUser(upd.fromUserId)) {
        ++stats_.unauthorizedRejected;
        if (upd.type == TelegramUpdateType::kCallbackQuery && upd.callbackQueryId[0] != '\0') {
            transport_.answerCallbackQuery(upd.callbackQueryId,
                                           "Unauthorized: administrator access required.", true);
        } else if (upd.type == TelegramUpdateType::kMessage && upd.chatId != 0) {
            transport_.sendMessage(upd.chatId,
                                   "Unauthorized: only configured administrators may use this bot.",
                                   nullptr);
        }
        return;
    }

    if (upd.type == TelegramUpdateType::kCallbackQuery) {
        handleCallbackQuery(upd, nowMs, utcEpochSec);
    } else if (upd.type == TelegramUpdateType::kMessage) {
        handleTextMessage(upd, nowMs, utcEpochSec);
    }
}

void TelegramBot::handleTextMessage(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    // Trim leading/trailing whitespace
    char cmd[192];
    snprintf(cmd, sizeof(cmd), "%s", upd.text);

    // Commands take priority and reset wizard
    if (cmd[0] == '/') {
        wizard_.clear();
        if (strncmp(cmd, "/start", 6) == 0) {
            bool regChanged = false;
            if (upd.isPrivateChat && upd.chatId > 0 && isAuthorizedUser(upd.fromUserId)) {
                regChanged = registerAuthorizedAdminChat(upd.fromUserId, upd.chatId);
            }
            char buf[768];
            TelegramUi::renderMainMenu(buildUiContext(nowMs, utcEpochSec), buf, sizeof(buf));
            InlineKeyboard kb = TelegramUi::mainMenuKeyboard();
            TelegramApiResult sendRes = callSendOrEdit(upd.chatId, 0, buf, &kb, nowMs);
            if (upd.isPrivateChat && upd.chatId > 0 && sendRes.ok && sendRes.messageId > 0) {
                markChatNotifiedByStart(upd.chatId, sendRes.messageId);
            } else if (regChanged) {
                saveStateToStorage();
            }
            return;
        }
        if (strncmp(cmd, "/status", 7) == 0) {
            char buf[768];
            TelegramUi::renderSystemStatusScreen(buildUiContext(nowMs, utcEpochSec), buf, sizeof(buf));
            InlineKeyboard kb = TelegramUi::statusScreenKeyboard();
            callSendOrEdit(upd.chatId, 0, buf, &kb, nowMs);
            return;
        }
        if (strncmp(cmd, "/wifi", 5) == 0) {
            char buf[768];
            TelegramUi::renderWifiSettingsScreen(wifi_.snapshot(), nullptr, buf, sizeof(buf));
            InlineKeyboard kb = TelegramUi::wifiSettingsKeyboard();
            callSendOrEdit(upd.chatId, 0, buf, &kb, nowMs);
            return;
        }
        if (strncmp(cmd, "/help", 5) == 0) {
            char buf[768];
            TelegramUi::renderHelpScreen(buf, sizeof(buf));
            InlineKeyboard kb = TelegramUi::backOnlyKeyboard();
            callSendOrEdit(upd.chatId, 0, buf, &kb, nowMs);
            return;
        }
        transport_.sendMessage(upd.chatId, "Unknown command. Send /start or /help.", nullptr);
        return;
    }

    if (wizard_.step != WifiWizardStep::kIdle &&
        wizard_.chatId == upd.chatId &&
        wizard_.userId == upd.fromUserId) {
        handleWizardInput(upd, nowMs);
    }
}

void TelegramBot::handleWizardInput(const TelegramUpdate& upd, uint32_t nowMs) {
    if (!upd.isPrivateChat) {
        wizard_.clear();
        transport_.sendMessage(upd.chatId,
            "Wi-Fi credentials are accepted ONLY in a private administrator chat.", nullptr);
        return;
    }

    if (wizard_.step == WifiWizardStep::kAwaitSsid) {
        const size_t len = strlen(upd.text);
        if (len == 0 || len > 32U) {
            transport_.sendMessage(upd.chatId,
                "Invalid SSID (must be 1 to 32 characters). Please enter SSID again or Cancel:",
                nullptr);
            return;
        }
        memcpy(wizard_.pendingSsid, upd.text, len);
        wizard_.pendingSsid[len] = '\0';
        wizard_.step = WifiWizardStep::kAwaitPassword;
        transport_.sendMessage(upd.chatId,
            "SSID accepted.\nNow enter the Wi-Fi password (8-63 chars, or send `-` for open network).\n"
            "(Gateway will attempt best-effort message deletion after receipt; this does not guarantee removal from Telegram history.)",
            nullptr);
        return;
    }

    if (wizard_.step == WifiWizardStep::kAwaitPassword) {
        // Best-effort deletion of credential message (never claim guaranteed removal)
        if (upd.messageId > 0) {
            transport_.deleteMessage(upd.chatId, upd.messageId);
        }

        const bool isOpen = (strcmp(upd.text, "-") == 0);
        const char* passCandidate = isOpen ? "" : upd.text;
        char reason[64] = {0};
        if (!WifiManager::validateCredentials(wizard_.pendingSsid, passCandidate, reason, sizeof(reason))) {
            transport_.sendMessage(upd.chatId,
                "Invalid Wi-Fi password format (WPA2 requires 8-63 characters, or '-' for open). Try again:",
                nullptr);
            return;
        }

        const size_t plen = strlen(passCandidate);
        if (plen >= sizeof(wizard_.pendingPass)) {
            return;
        }
        memcpy(wizard_.pendingPass, passCandidate, plen);
        wizard_.pendingPass[plen] = '\0';
        wizard_.hasPassword = !isOpen;
        wizard_.step = WifiWizardStep::kAwaitConfirm;

        char buf[512];
        TelegramUi::renderWifiConfirmPrompt(wizard_.pendingSsid, wizard_.hasPassword, buf, sizeof(buf));
        InlineKeyboard kb = TelegramUi::wifiConfirmKeyboard();
        callSendOrEdit(upd.chatId, 0, buf, &kb, nowMs);
    }
}

void TelegramBot::handleCallbackQuery(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    if (!validateCallbackData(upd.text)) {
        ++stats_.invalidCallbacksRejected;
        transport_.answerCallbackQuery(upd.callbackQueryId, "Invalid callback payload.", true);
        return;
    }

    for (size_t i = 0; i < kButtonRouteCount; ++i) {
        if (strcmp(upd.text, kButtonRoutes[i].callbackData) == 0) {
            (this->*kButtonRoutes[i].handler)(upd, nowMs, utcEpochSec);
            return;
        }
    }

    ++stats_.unknownCallbacksRejected;
    transport_.answerCallbackQuery(upd.callbackQueryId, "Unknown action.", true);
}

void TelegramBot::onMenuMain(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    wizard_.clear();
    transport_.answerCallbackQuery(upd.callbackQueryId, "Main Menu", false);
    char buf[768];
    TelegramUi::renderMainMenu(buildUiContext(nowMs, utcEpochSec), buf, sizeof(buf));
    InlineKeyboard kb = TelegramUi::mainMenuKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
}

void TelegramBot::onRefreshMain(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    onMenuMain(upd, nowMs, utcEpochSec);
}

void TelegramBot::onMenuLight(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    wizard_.clear();
    transport_.answerCallbackQuery(upd.callbackQueryId, "Light Control", false);
    char buf[768];
    TelegramUi::renderLightControlScreen(buildUiContext(nowMs, utcEpochSec),
                                         lastLightResult_.valid ? &lastLightResult_ : nullptr,
                                         nullptr, buf, sizeof(buf));
    InlineKeyboard kb = TelegramUi::lightControlKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
}

void TelegramBot::onMenuPole(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    wizard_.clear();
    transport_.answerCallbackQuery(upd.callbackQueryId, "Pole Connection", false);
    char buf[768];
    TelegramUi::renderPoleConnectionScreen(buildUiContext(nowMs, utcEpochSec),
                                           lastPoleTestResult_.valid ? &lastPoleTestResult_ : nullptr,
                                           nullptr, buf, sizeof(buf));
    InlineKeyboard kb = TelegramUi::poleConnectionKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
}

void TelegramBot::onMenuWifi(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    (void)utcEpochSec;
    wizard_.clear();
    transport_.answerCallbackQuery(upd.callbackQueryId, "Wi-Fi Settings", false);
    char buf[768];
    TelegramUi::renderWifiSettingsScreen(wifi_.snapshot(), nullptr, buf, sizeof(buf));
    InlineKeyboard kb = TelegramUi::wifiSettingsKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
}

void TelegramBot::onMenuStatus(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    wizard_.clear();
    transport_.answerCallbackQuery(upd.callbackQueryId, "System Status", false);
    char buf[768];
    TelegramUi::renderSystemStatusScreen(buildUiContext(nowMs, utcEpochSec), buf, sizeof(buf));
    InlineKeyboard kb = TelegramUi::statusScreenKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
}

void TelegramBot::onMenuHelp(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    (void)utcEpochSec;
    wizard_.clear();
    transport_.answerCallbackQuery(upd.callbackQueryId, "Help", false);
    char buf[768];
    TelegramUi::renderHelpScreen(buf, sizeof(buf));
    InlineKeyboard kb = TelegramUi::backOnlyKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
}

void TelegramBot::queuePoleCommand(const TelegramUpdate& upd,
                                   protocol::CommandCode cmd,
                                   bool isPoleScreen,
                                   uint32_t nowMs,
                                   uint32_t utcEpochSec) {
    // Acknowledge callback promptly (never treated as execution proof!)
    transport_.answerCallbackQuery(upd.callbackQueryId, "Request accepted. Sending via LoRa...", false);

    uint32_t cmdId = 0;
    if (!lora_.enqueueCommand(cmd, upd.chatId, upd.messageId, nowMs, utcEpochSec, &cmdId)) {
        const char* errMsg = lora_.isBusy()
            ? "COMMAND_FAILED: LoRa channel busy with an active command."
            : "COMMAND_FAILED: LoRa radio or security channel is not ready.";
        char buf[768];
        if (isPoleScreen) {
            TelegramUi::renderPoleConnectionScreen(buildUiContext(nowMs, utcEpochSec),
                                                   nullptr, errMsg, buf, sizeof(buf));
            InlineKeyboard kb = TelegramUi::poleConnectionKeyboard();
            callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
        } else {
            TelegramUi::renderLightControlScreen(buildUiContext(nowMs, utcEpochSec),
                                                 nullptr, errMsg, buf, sizeof(buf));
            InlineKeyboard kb = TelegramUi::lightControlKeyboard();
            callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
        }
        return;
    }

    lastCmdIsPoleScreen_ = isPoleScreen;
    char stateMsg[96];
    snprintf(stateMsg, sizeof(stateMsg), "%s (Command ID #%lu)",
             protocol::responseStateToStr(protocol::ResponseState::kCommandQueued),
             static_cast<unsigned long>(cmdId));

    char buf[768];
    if (isPoleScreen) {
        TelegramUi::renderPoleConnectionScreen(buildUiContext(nowMs, utcEpochSec),
                                               nullptr, stateMsg, buf, sizeof(buf));
        InlineKeyboard kb = TelegramUi::poleConnectionKeyboard();
        callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
    } else {
        TelegramUi::renderLightControlScreen(buildUiContext(nowMs, utcEpochSec),
                                             nullptr, stateMsg, buf, sizeof(buf));
        InlineKeyboard kb = TelegramUi::lightControlKeyboard();
        callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
    }
}

void TelegramBot::onLightOn(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    queuePoleCommand(upd, protocol::CommandCode::kLightOn, false, nowMs, utcEpochSec);
}

void TelegramBot::onLightOff(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    queuePoleCommand(upd, protocol::CommandCode::kLightOff, false, nowMs, utcEpochSec);
}

void TelegramBot::onLightRefresh(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    queuePoleCommand(upd, protocol::CommandCode::kStatusQuery, false, nowMs, utcEpochSec);
}

void TelegramBot::onPoleStatus(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    onMenuPole(upd, nowMs, utcEpochSec);
}

void TelegramBot::onPoleTest(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    queuePoleCommand(upd, protocol::CommandCode::kCommTest, true, nowMs, utcEpochSec);
}

void TelegramBot::onPoleRefresh(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    queuePoleCommand(upd, protocol::CommandCode::kStatusQuery, true, nowMs, utcEpochSec);
}

void TelegramBot::onWifiStatus(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    onMenuWifi(upd, nowMs, utcEpochSec);
}

void TelegramBot::onWifiChangeAll(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    (void)utcEpochSec;
    if (!upd.isPrivateChat) {
        transport_.answerCallbackQuery(upd.callbackQueryId,
            "Wi-Fi changes require a private admin chat.", true);
        return;
    }
    wizard_.clear();
    wizard_.step = WifiWizardStep::kAwaitSsid;
    wizard_.chatId = upd.chatId;
    wizard_.userId = upd.fromUserId;
    transport_.answerCallbackQuery(upd.callbackQueryId, "Enter new Wi-Fi SSID", false);
    InlineKeyboard kb = TelegramUi::backOnlyKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId,
        "\xE2\x9C\x8F\xEF\xB8\x8F CHANGE WI-FI\n\nPlease reply with the new Wi-Fi SSID (1-32 characters):",
        &kb, nowMs);
}

void TelegramBot::onWifiChangeSsid(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    onWifiChangeAll(upd, nowMs, utcEpochSec);
}

void TelegramBot::onWifiChangePass(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    (void)utcEpochSec;
    if (!upd.isPrivateChat) {
        transport_.answerCallbackQuery(upd.callbackQueryId,
            "Wi-Fi changes require a private admin chat.", true);
        return;
    }
    WifiStatusSnapshot snap = wifi_.snapshot();
    if (snap.ssid[0] == '\0' || strcmp(snap.ssid, "UNPROVISIONED") == 0) {
        transport_.answerCallbackQuery(upd.callbackQueryId, "No existing SSID; enter SSID first.", true);
        onWifiChangeAll(upd, nowMs, utcEpochSec);
        return;
    }
    wizard_.clear();
    wizard_.step = WifiWizardStep::kAwaitPassword;
    wizard_.chatId = upd.chatId;
    wizard_.userId = upd.fromUserId;
    wizard_.keepExistingSsid = true;
    snprintf(wizard_.pendingSsid, sizeof(wizard_.pendingSsid), "%s", snap.ssid);

    transport_.answerCallbackQuery(upd.callbackQueryId, "Enter new Wi-Fi password", false);
    InlineKeyboard kb = TelegramUi::backOnlyKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId,
        "\xF0\x9F\x94\x90 CHANGE WI-FI PASSWORD\n\n"
        "Target SSID remains unchanged. Reply with the new Wi-Fi password (8-63 chars, or '-' for open):",
        &kb, nowMs);
}

void TelegramBot::onWifiConfirm(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    (void)utcEpochSec;
    if (!upd.isPrivateChat || wizard_.step != WifiWizardStep::kAwaitConfirm ||
        wizard_.chatId != upd.chatId || wizard_.userId != upd.fromUserId) {
        transport_.answerCallbackQuery(upd.callbackQueryId, "No pending Wi-Fi change to confirm.", true);
        return;
    }

    char err[64] = {0};
    const bool started = wifi_.beginPendingReplacement(
        wizard_.pendingSsid, wizard_.pendingPass, nowMs, err, sizeof(err));

    // Immediately scrub password from wizard RAM regardless of outcome
    wizard_.clear();

    if (!started) {
        transport_.answerCallbackQuery(upd.callbackQueryId, "Wi-Fi change rejected.", true);
        char buf[768];
        TelegramUi::renderWifiSettingsScreen(wifi_.snapshot(), err, buf, sizeof(buf));
        InlineKeyboard kb = TelegramUi::wifiSettingsKeyboard();
        callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
        return;
    }

    pendingNotifyChatId_ = upd.chatId;
    waitingPendingNotify_ = true;
    suppressPendingWifiTransition_ = sessionOnline_;
    transport_.answerCallbackQuery(upd.callbackQueryId, "Testing new Wi-Fi...", false);
    char buf[768];
    TelegramUi::renderWifiSettingsScreen(
        wifi_.snapshot(),
        "Connecting to pending Wi-Fi and verifying Telegram API. Previous credentials kept for automatic rollback.",
        buf, sizeof(buf));
    InlineKeyboard kb = TelegramUi::wifiSettingsKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
}

void TelegramBot::onWifiCancel(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec) {
    (void)utcEpochSec;
    wizard_.clear();
    transport_.answerCallbackQuery(upd.callbackQueryId, "Wi-Fi change cancelled.", false);
    char buf[768];
    TelegramUi::renderWifiSettingsScreen(wifi_.snapshot(), "Change cancelled.", buf, sizeof(buf));
    InlineKeyboard kb = TelegramUi::wifiSettingsKeyboard();
    callSendOrEdit(upd.chatId, upd.messageId, buf, &kb, nowMs);
}

void TelegramBot::onLoraCommandCompleted(const CompletedLoraResult& result,
                                         uint32_t nowMs,
                                         uint32_t utcEpochSec) {
    if (!result.valid || result.tgChatId == 0) {
        return;
    }

    const bool isPoleView = (result.cmdCode == protocol::CommandCode::kCommTest) ||
                            (lastCmdIsPoleScreen_ && result.cmdCode == protocol::CommandCode::kStatusQuery);

    if (isPoleView) {
        lastPoleTestResult_ = result;
    } else {
        lastLightResult_ = result;
    }

    if (!botVerified_) {
        return;
    }

    char buf[1024];
    if (isPoleView) {
        TelegramUi::renderPoleConnectionScreen(buildUiContext(nowMs, utcEpochSec),
                                               &lastPoleTestResult_, nullptr, buf, sizeof(buf));
        InlineKeyboard kb = TelegramUi::poleConnectionKeyboard();
        callSendOrEdit(result.tgChatId, result.tgMessageId, buf, &kb, nowMs);
    } else {
        TelegramUi::renderLightControlScreen(buildUiContext(nowMs, utcEpochSec),
                                             &lastLightResult_, nullptr, buf, sizeof(buf));
        InlineKeyboard kb = TelegramUi::lightControlKeyboard();
        callSendOrEdit(result.tgChatId, result.tgMessageId, buf, &kb, nowMs);
    }
}

SystemUiContext TelegramBot::buildUiContext(uint32_t nowMs, uint32_t utcEpochSec) const {
    SystemUiContext ctx{};
    ctx.wifi = wifi_.snapshot();
    ctx.pole = lora_.linkSnapshot(nowMs);
    ctx.telegramVerified = botVerified_;
    snprintf(ctx.botUsername, sizeof(ctx.botUsername), "%s", identity_.username);
    snprintf(ctx.lastTgError, sizeof(ctx.lastTgError), "%s", lastApiError_);
    ctx.uptimeSec = nowMs / 1000UL;
    ctx.utcEpochSec = utcEpochSec;
    ctx.loraReady = loraReady_;
    ctx.cryptoReady = cryptoReady_;
    return ctx;
}

} // namespace gateway
} // namespace mscb
