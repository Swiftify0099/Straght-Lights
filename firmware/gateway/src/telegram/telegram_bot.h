#pragma once
/**
 * @file telegram_bot.h
 * @brief Non-blocking Telegram Bot controller: getMe verification, offset-tracked
 *        getUpdates, admin authorization, button dispatch table, Wi-Fi wizard,
 *        and truthful LoRa command completion updates.
 */

#include "telegram_protocol.h"
#include "telegram_ui.h"
#include "wifi/wifi_manager.h"
#include "lora/gateway_lora_manager.h"
#include <stddef.h>
#include <stdint.h>

namespace mscb {
namespace gateway {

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
};

class TelegramBot {
public:
    TelegramBot(ITelegramTransport& transport,
                WifiManager& wifi,
                GatewayLoraManager& lora,
                const int64_t* adminIds,
                size_t adminCount);
    ~TelegramBot();

    void setHardwareReadyFlags(bool loraReady, bool cryptoReady);

    // Non-blocking tick: verifies bot, polls updates, drives Wi-Fi pending verify
    void update(uint32_t nowMs, uint32_t utcEpochSec, bool systemTimeValid);

    // Called by app loop when GatewayLoraManager finishes a command (ACK or timeout)
    void onLoraCommandCompleted(const CompletedLoraResult& result,
                                uint32_t nowMs,
                                uint32_t utcEpochSec);

    // Direct test / diagnostics helpers
    bool verifyBotNow(uint32_t nowMs);
    bool isBotVerified() const { return botVerified_; }
    bool isAuthorizedUser(int64_t userId) const;
    int64_t nextUpdateOffset() const { return nextUpdateOffset_; }
    const char* lastApiError() const { return lastApiError_; }
    const TelegramStats& stats() const { return stats_; }

    // Button registry introspection for automated tests
    static size_t registeredButtonCount();
    static const char* registeredButtonId(size_t index);

private:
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
    void recordApiOutcome(const TelegramApiResult& res, uint32_t nowMs);
    TelegramApiResult callSendOrEdit(int64_t chatId, int32_t messageId,
                                     const char* text, const InlineKeyboard* kb,
                                     uint32_t nowMs);

    ITelegramTransport& transport_;
    WifiManager& wifi_;
    GatewayLoraManager& lora_;
    const int64_t* adminIds_;
    size_t adminCount_;

    bool loraReady_ = false;
    bool cryptoReady_ = false;
    bool botVerified_ = false;
    TelegramBotIdentity identity_{};
    char lastApiError_[64] = {0};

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
