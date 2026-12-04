#pragma once
/**
 * @file telegram_ui.h
 * @brief Consistent Telegram menus, callback action IDs, and truthful status renderers.
 */

#include "telegram_protocol.h"
#include "lora/gateway_lora_manager.h"
#include "wifi/wifi_manager.h"
#include <stddef.h>

namespace mscb {
namespace gateway {

// Short, unique callback_data action identifiers (all <= 10 bytes, within 1..64 bytes)
namespace tg_cb {
    static constexpr const char* kMenuMain       = "m:main";
    static constexpr const char* kMenuLight      = "m:light";
    static constexpr const char* kMenuPole       = "m:pole";
    static constexpr const char* kMenuWifi       = "m:wifi";
    static constexpr const char* kMenuStatus     = "m:stat";
    static constexpr const char* kMenuHelp       = "m:help";
    static constexpr const char* kRefreshMain    = "a:ref_main";

    static constexpr const char* kLightOn        = "c:on";
    static constexpr const char* kLightOff       = "c:off";
    static constexpr const char* kLightRefresh   = "c:stat";

    static constexpr const char* kPoleStatus     = "p:stat";
    static constexpr const char* kPoleTest       = "p:test";
    static constexpr const char* kPoleRefresh    = "p:ref";

    static constexpr const char* kWifiStatus     = "w:stat";
    static constexpr const char* kWifiChangeAll  = "w:chg";
    static constexpr const char* kWifiChangeSsid = "w:ssid";
    static constexpr const char* kWifiChangePass = "w:pass";
    static constexpr const char* kWifiConfirm    = "w:confirm";
    static constexpr const char* kWifiCancel     = "w:cancel";
} // namespace tg_cb

struct SystemUiContext {
    WifiStatusSnapshot wifi{};
    PoleLinkSnapshot pole{};
    bool telegramVerified = false;
    char botUsername[48] = {0};
    char lastTgError[64] = {0};
    uint32_t uptimeSec = 0;
    uint32_t utcEpochSec = 0;
    bool loraReady = false;
    bool cryptoReady = false;
};

class TelegramUi {
public:
    static InlineKeyboard mainMenuKeyboard();
    static InlineKeyboard lightControlKeyboard();
    static InlineKeyboard poleConnectionKeyboard();
    static InlineKeyboard wifiSettingsKeyboard();
    static InlineKeyboard wifiConfirmKeyboard();
    static InlineKeyboard backOnlyKeyboard();
    static InlineKeyboard statusScreenKeyboard();

    static void renderMainMenu(const SystemUiContext& ctx, char* outText, size_t maxLen);
    static void renderOnlineNotificationMenu(const SystemUiContext& ctx,
                                             bool isReconnect,
                                             uint32_t outageDurationSec,
                                             const char* outageReason,
                                             char* outText,
                                             size_t maxLen);
    static void renderLightControlScreen(const SystemUiContext& ctx,
                                         const CompletedLoraResult* latestCmd,
                                         const char* inFlightStatus,
                                         char* outText, size_t maxLen);
    static void renderPoleConnectionScreen(const SystemUiContext& ctx,
                                             const CompletedLoraResult* testResult,
                                             const char* inFlightStatus,
                                             char* outText, size_t maxLen);
    static void renderWifiSettingsScreen(const WifiStatusSnapshot& wifi,
                                         const char* note,
                                         char* outText, size_t maxLen);
    static void renderWifiConfirmPrompt(const char* pendingSsid,
                                        bool passwordProvided,
                                        char* outText, size_t maxLen);
    static void renderSystemStatusScreen(const SystemUiContext& ctx, char* outText, size_t maxLen);
    static void renderHelpScreen(char* outText, size_t maxLen);

    static void formatTimestampUtc(uint32_t utcEpochSec, uint32_t lastAckUptimeMs,
                                   char* outBuf, size_t maxLen);
};

} // namespace gateway
} // namespace mscb
