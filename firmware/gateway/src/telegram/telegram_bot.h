#pragma once
/**
 * @file telegram_bot.h
 * @brief Non-blocking Telegram Bot controller: getMe verification, offset-tracked
 *        getUpdates, admin authorization, button dispatch table, Wi-Fi wizard,
 *        and truthful LoRa command completion updates.
 */

#include "telegram_protocol.h"
#include "telegram_ui.h"
#include "storage/gateway_storage.h"
#include "wifi/wifi_manager.h"
#include "lora/gateway_lora_manager.h"
#include <stddef.h>
#include <stdint.h>

namespace mscb {
namespace gateway {

enum class GatewayAvailabilityState : uint8_t {
    kWifiDisconnected = 0,
    kWifiConnecting,
    kWifiConnected,
    kNtpWaiting,
    kTelegramVerifying,
    kTelegramOnline,
    kTelegramDegraded,
    kTelegramOffline
};

enum class OnlineNotifyState : uint8_t {
    kIdle = 0,
    kNotificationPending,
    kNotificationDelivered,
    kWaitingForAdminStart,
    kDeliveryFailed,
    kDeliveryUnknown
};

enum class WifiWizardStep : uint8_t {
    kIdle = 0,
    kAwaitSsid,
    kAwaitPassword,
    kAwaitConfirm
};

struct TelegramStats {
    uint32_t updatesProcessed = 0;
    uint32_t duplicateUpdatesIgnored = 0;
    uint32_t unauthorizedRejected = 0;
    uint32_t unknownCallbacksRejected = 0;
    uint32_t invalidCallbacksRejected = 0;
    uint32_t rateLimitHits = 0;
    uint32_t apiErrors = 0;
    uint32_t onlineSessionsStarted = 0;
    uint32_t offlineTransitions = 0;
    uint32_t notificationsDelivered = 0;
    uint32_t notificationsFailed = 0;
    uint32_t notificationsUnknown = 0;
    uint32_t duplicatesSuppressed = 0;
};

class TelegramBot {
public:
    TelegramBot(ITelegramTransport& transport,
                WifiManager& wifi,
                GatewayLoraManager& lora,
                const int64_t* adminIds,
                size_t adminCount,
                IGatewayStorage* storage = nullptr);
    ~TelegramBot();

    bool begin();
    void setHardwareReadyFlags(bool loraReady, bool cryptoReady);
    void setStabilityPeriodMs(uint32_t stabilityMs);

    // Non-blocking tick: verifies bot, polls updates, drives Wi-Fi pending verify
    void update(uint32_t nowMs, uint32_t utcEpochSec, bool systemTimeValid);

    // Called by app loop when GatewayLoraManager finishes a command (ACK or timeout)
    void onLoraCommandCompleted(const CompletedLoraResult& result,
                                uint32_t nowMs,
                                uint32_t utcEpochSec);

    // Direct test / diagnostics helpers
    bool verifyBotNow(uint32_t nowMs);
    bool isBotVerified() const { return botVerified_; }
    bool isOnline() const { return availabilityState_ == GatewayAvailabilityState::kTelegramOnline; }
    GatewayAvailabilityState availabilityState() const { return availabilityState_; }
    OnlineNotifyState notifyState() const { return notifyState_; }
    uint32_t onlineSessionSeq() const { return onlineSessionSeq_; }
    uint32_t lastNotifiedSessionSeq() const { return lastNotifiedSessionSeq_; }
    size_t registeredAdminCount() const { return registeredAdminCount_; }
    int64_t registeredAdminChatId(size_t index) const;
    uint32_t lastApiSuccessMs() const { return lastApiSuccessMs_; }
    uint32_t lastApiFailureMs() const { return lastApiFailureMs_; }
    uint8_t consecutiveErrors() const { return consecutiveErrors_; }
    bool isRateLimited(uint32_t nowMs) const;
    bool isAuthorizedUser(int64_t userId) const;
    int64_t nextUpdateOffset() const { return nextUpdateOffset_; }
    const char* lastApiError() const { return lastApiError_; }
    const TelegramStats& stats() const { return stats_; }

    static const char* availabilityStateToStr(GatewayAvailabilityState state);
    static const char* notifyStateToStr(OnlineNotifyState state);

    // Button registry introspection for automated tests
    static size_t registeredButtonCount();
    static const char* registeredButtonId(size_t index);

private:
    enum class ChatDeliveryPhase : uint8_t {
        kPending = 0,
        kDelivered,
        kFailed,
        kUnknown
    };

    struct AdminChatEntry {
        int64_t userId = 0;
        int64_t chatId = 0;
        int32_t lastMenuMessageId = 0;
        ChatDeliveryPhase deliveryPhase = ChatDeliveryPhase::kPending;
        uint8_t sendAttempts = 0;
        uint32_t nextAttemptMs = 0;
    };
    using ButtonHandler = void (TelegramBot::*)(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    struct ButtonRoute {
        const char* callbackData;
        ButtonHandler handler;
    };

    static const ButtonRoute kButtonRoutes[];
    static const size_t kButtonRouteCount;

    struct WifiWizardState {
        WifiWizardStep step = WifiWizardStep::kIdle;
        int64_t chatId = 0;
        int64_t userId = 0;
        bool keepExistingSsid = false;
        char pendingSsid[33] = {0};
        char pendingPass[65] = {0};
        bool hasPassword = false;

        void clear();
    };

    void handleUpdate(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void handleTextMessage(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void handleCallbackQuery(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void handleWizardInput(const TelegramUpdate& upd, uint32_t nowMs);

    // Registered button handlers
    void onMenuMain(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onMenuLight(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onMenuPole(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onMenuWifi(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onMenuStatus(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onMenuHelp(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onRefreshMain(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);

    void onLightOn(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onLightOff(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onLightRefresh(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);

    void onPoleStatus(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onPoleTest(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onPoleRefresh(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);

    void onWifiStatus(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onWifiChangeAll(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onWifiChangeSsid(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onWifiChangePass(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onWifiConfirm(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);
    void onWifiCancel(const TelegramUpdate& upd, uint32_t nowMs, uint32_t utcEpochSec);

    void queuePoleCommand(const TelegramUpdate& upd,
                          protocol::CommandCode cmd,
                          bool isPoleScreen,
                          uint32_t nowMs,
                          uint32_t utcEpochSec);

    SystemUiContext buildUiContext(uint32_t nowMs, uint32_t utcEpochSec) const;
    void recordApiOutcome(const TelegramApiResult& res, uint32_t nowMs, bool isChatTargetedCall = false);
    TelegramApiResult callSendOrEdit(int64_t chatId, int32_t messageId,
                                     const char* text, const InlineKeyboard* kb,
                                     uint32_t nowMs);

    void ensureStateLoaded();
    void saveStateToStorage();
    bool isPendingWifiSuppressed() const;
    void setAvailabilityState(GatewayAvailabilityState nextState, const char* detail = nullptr);
    void openOnlineSession(uint32_t nowMs, uint32_t utcEpochSec);
    void closeOnlineSessionIfActive(uint32_t nowMs, uint32_t utcEpochSec, const char* reason);
    void processOnlineNotifications(uint32_t nowMs, uint32_t utcEpochSec);
    bool registerAuthorizedAdminChat(int64_t userId, int64_t chatId);
    void markChatNotifiedByStart(int64_t chatId, int32_t messageId);
    static bool hasValidIpAddress(const char* ip);
    static bool isPermanentSendFailure(const TelegramApiResult& res);
    static bool isAmbiguousSendResult(const TelegramApiResult& res);

    ITelegramTransport& transport_;
    WifiManager& wifi_;
    GatewayLoraManager& lora_;
    const int64_t* adminIds_;
    size_t adminCount_;
    IGatewayStorage* storage_ = nullptr;

    bool stateLoaded_ = false;
    bool loraReady_ = false;
    bool cryptoReady_ = false;
    bool botVerified_ = false;
    TelegramBotIdentity identity_{};
    char lastApiError_[64] = {0};

    GatewayAvailabilityState availabilityState_ = GatewayAvailabilityState::kWifiDisconnected;
    OnlineNotifyState notifyState_ = OnlineNotifyState::kIdle;
    uint32_t stabilityPeriodMs_ = 0;

    bool sessionOnline_ = false;
    bool bootSessionOpened_ = false;
    uint32_t onlineSessionSeq_ = 0;
    uint32_t lastNotifiedSessionSeq_ = 0;
    bool currentSessionIsReconnect_ = false;
    bool hasOutageToReport_ = false;
    uint32_t offlineSinceMs_ = 0;
    uint32_t offlineSinceUtcSec_ = 0;
    uint32_t lastOutageDurationSec_ = 0;
    char lastOutageReason_[48] = {0};

    bool hasCandidateStableStart_ = false;
    uint32_t candidateOnlineSinceMs_ = 0;
    bool hasAttemptedInitialVerify_ = false;
    uint32_t lastApiSuccessMs_ = 0;
    uint32_t lastApiFailureMs_ = 0;
    uint32_t lastKnownUtcSec_ = 0;
    bool waitingStartLoggedForSession_ = false;
    bool suppressPendingWifiTransition_ = false;

    AdminChatEntry registeredAdmins_[kMaxRegisteredAdminChats]{};
    size_t registeredAdminCount_ = 0;

    int64_t nextUpdateOffset_ = 0;
    uint32_t lastPollMs_ = 0;
    uint32_t retryAfterUntilMs_ = 0;
    uint32_t backoffUntilMs_ = 0;
    uint8_t consecutiveErrors_ = 0;

    WifiWizardState wizard_{};
    int64_t pendingNotifyChatId_ = 0;
    bool waitingPendingNotify_ = false;

    bool lastCmdIsPoleScreen_ = false;
    CompletedLoraResult lastLightResult_{};
    CompletedLoraResult lastPoleTestResult_{};
    TelegramStats stats_{};
};

} // namespace gateway
} // namespace mscb
