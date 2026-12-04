#include "../native/test_harness.h"
#include "../native/mocks.h"
#include "../native/win_cng_crypto.h"
#include "diagnostics/gateway_diagnostics.h"
#include "telegram/telegram_bot.h"
#include "telegram/telegram_ui.h"
#include "config/build_config.h"
#include <set>
#include <string>
#include <vector>

using namespace mscb::gateway;
using namespace mscb::test;
using namespace mscb::protocol;
using namespace mscb::security;

namespace {
const int64_t kAdmins[] = { 5505296197LL };
const uint8_t kMasterKey[32] = {
    0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xAA,0xBB,0xCC,0xDD,0xEE,0xFF,0x01,
    0x10,0x20,0x30,0x40,0x50,0x60,0x70,0x80,0x90,0xA0,0xB0,0xC0,0xD0,0xE0,0xF0,0x02
};
const uint8_t kSalt[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};

struct TgFixture {
    InMemoryGatewayStorage storage;
    MockWifiHal wifiHal;
    WifiManager wifi;
    WinCngCryptoBackend crypto;
    SecureChannel channel;
    MockLoraRadio radio;
    GatewayLoraManager lora;
    MockTelegramTransport tgTransport;
    TelegramBot bot;

    TgFixture()
        : wifi(wifiHal, storage),
          channel(crypto),
          lora(0x0001U, 0x0002U, radio, channel, storage),
          bot(tgTransport, wifi, lora, kAdmins, 1) {
        wifiHal.nextStatus = WifiHalStatus::kConnected;
        wifi.begin(100UL, "TestNet", "TestPass123", "MSCB-GW-SETUP", "SetupPass123");
        wifi.update(200UL);

        uint32_t ep = 0;
        storage.incrementAndGetBootEpoch(ep);
        channel.init(kMasterKey, kSalt, 0x0001U, 0x0002U, ep, 0U);
        LoraRadioConfig cfg{};
        radio.begin(cfg);
        bot.setHardwareReadyFlags(true, true);
    }
};

TelegramUpdate makeTextUpd(int64_t updId, int64_t userId, int64_t chatId, const char* text,
                           bool isPrivate = true, int32_t msgId = 10) {
    TelegramUpdate u{};
    u.updateId = updId;
    u.type = TelegramUpdateType::kMessage;
    u.fromUserId = userId;
    u.chatId = chatId;
    u.messageId = msgId;
    u.isPrivateChat = isPrivate;
    snprintf(u.text, sizeof(u.text), "%s", text);
    return u;
}

TelegramUpdate makeCbUpd(int64_t updId, int64_t userId, int64_t chatId, const char* data,
                         const char* cbId = "cb1", bool isPrivate = true, int32_t msgId = 100) {
    TelegramUpdate u{};
    u.updateId = updId;
    u.type = TelegramUpdateType::kCallbackQuery;
    u.fromUserId = userId;
    u.chatId = chatId;
    u.messageId = msgId;
    u.isPrivateChat = isPrivate;
    snprintf(u.callbackQueryId, sizeof(u.callbackQueryId), "%s", cbId);
    snprintf(u.text, sizeof(u.text), "%s", data);
    return u;
}
} // namespace

MSCB_TEST(Telegram, GetMeVerificationAndHonestFailureReporting) {
    TgFixture fx;
    EXPECT_TRUE(fx.bot.verifyBotNow(1000UL));
    EXPECT_TRUE(fx.bot.isBotVerified());

    // Simulate invalid bot identity (is_bot = false) -> MUST NOT report verified!
    fx.tgTransport.nextIdentity.isBot = false;
    EXPECT_FALSE(fx.bot.verifyBotNow(2000UL));
    EXPECT_FALSE(fx.bot.isBotVerified());
    EXPECT_STREQ(fx.bot.lastApiError(), "INVALID_GETME_IDENTITY");

    // Simulate HTTP 401 unauthorized token -> reports real error
    fx.tgTransport.nextGetMeRes = makeApiResult(false, 401, 401, 0, "Unauthorized", 0);
    EXPECT_FALSE(fx.bot.verifyBotNow(3000UL));
    EXPECT_FALSE(fx.bot.isBotVerified());
    EXPECT_STREQ(fx.bot.lastApiError(), "Unauthorized");
}

MSCB_TEST(Telegram, UpdateOffsetTrackingAndDuplicateUpdateIgnored) {
    TgFixture fx;
    EXPECT_TRUE(fx.bot.verifyBotNow(1000UL));

    fx.tgTransport.incomingQueue.push_back(makeTextUpd(10LL, 5505296197LL, 5505296197LL, "/start"));
    fx.tgTransport.incomingQueue.push_back(makeTextUpd(11LL, 5505296197LL, 5505296197LL, "/help"));
    fx.bot.update(3000UL, 1765000000UL, true);

    EXPECT_EQ(fx.bot.nextUpdateOffset(), 12LL);
    EXPECT_EQ(fx.bot.stats().updatesProcessed, 2U);

    // Inject stale duplicate updateId=11 -> MUST be ignored!
    fx.tgTransport.incomingQueue.push_back(makeTextUpd(11LL, 5505296197LL, 5505296197LL, "/start"));
    fx.bot.update(5000UL, 1765000000UL, true);
    EXPECT_EQ(fx.bot.stats().duplicateUpdatesIgnored, 1U);
    EXPECT_EQ(fx.bot.stats().updatesProcessed, 2U);
    EXPECT_EQ(fx.tgTransport.observedOffsets.back(), 12LL);
}

MSCB_TEST(Telegram, AuthorizedAndUnauthorizedUserRejection) {
    TgFixture fx;
    EXPECT_TRUE(fx.bot.verifyBotNow(1000UL));

    // Unauthorized user sends /start and presses LIGHT ON callback
    fx.tgTransport.incomingQueue.push_back(makeTextUpd(1LL, 999999LL, 999999LL, "/start"));
    fx.tgTransport.incomingQueue.push_back(makeCbUpd(2LL, 999999LL, 999999LL, tg_cb::kLightOn, "unauth_cb"));
    fx.bot.update(3000UL, 1765000000UL, true);

    EXPECT_EQ(fx.bot.stats().unauthorizedRejected, 2U);
    EXPECT_FALSE(fx.lora.isBusy()); // NEVER queued LoRa command!
    EXPECT_EQ(fx.radio.txLog.size(), 0U);
    EXPECT_EQ(fx.tgTransport.answeredCallbacks.size(), 1U);
    EXPECT_TRUE(fx.tgTransport.answeredCallbacks[0].showAlert);

    // Authorized admin sends /status and /wifi
    fx.tgTransport.incomingQueue.push_back(makeTextUpd(3LL, 5505296197LL, 5505296197LL, "/status"));
    fx.tgTransport.incomingQueue.push_back(makeTextUpd(4LL, 5505296197LL, 5505296197LL, "/wifi"));
    fx.bot.update(5000UL, 1765000000UL, true);
    EXPECT_EQ(fx.bot.stats().unauthorizedRejected, 2U);
    EXPECT_CONTAINS(fx.tgTransport.sentMessages[1].text.c_str(), "SYSTEM STATUS");
    EXPECT_CONTAINS(fx.tgTransport.sentMessages[2].text.c_str(), "WI-FI SETTINGS");
}

MSCB_TEST(Telegram, EveryButtonRegisteredValidAndExecutable) {
    // 1. Validate all UI keyboards against Telegram Bot API 1..64 byte rule
    InlineKeyboard kbs[] = {
        TelegramUi::mainMenuKeyboard(),
        TelegramUi::lightControlKeyboard(),
        TelegramUi::poleConnectionKeyboard(),
        TelegramUi::wifiSettingsKeyboard(),
        TelegramUi::wifiConfirmKeyboard(),
        TelegramUi::backOnlyKeyboard(),
        TelegramUi::statusScreenKeyboard()
    };

    std::set<std::string> displayedCallbacks;
    for (const auto& kb : kbs) {
        EXPECT_TRUE(kb.validateAll());
        for (size_t r = 0; r < kb.numRows; ++r) {
            for (size_t c = 0; c < kb.rowCounts[r]; ++c) {
                displayedCallbacks.insert(kb.rows[r][c].callbackData);
            }
        }
    }

    // Ensure every displayed button is in TelegramBot's registered dispatch table
    std::set<std::string> registeredCallbacks;
    for (size_t i = 0; i < TelegramBot::registeredButtonCount(); ++i) {
        registeredCallbacks.insert(TelegramBot::registeredButtonId(i));
    }
    for (const auto& cb : displayedCallbacks) {
        EXPECT_TRUE(registeredCallbacks.count(cb) == 1);
    }

    // 2. Execute EVERY registered button through TelegramBot!
    int64_t nextUpd = 100;
    for (const auto& cb : registeredCallbacks) {
        TgFixture fx;
        EXPECT_TRUE(fx.bot.verifyBotNow(1000UL));
        if (cb == tg_cb::kWifiConfirm) {
            // Walk wizard up to kAwaitConfirm first so kWifiConfirm executes real replacement
            fx.tgTransport.incomingQueue.push_back(makeCbUpd(nextUpd++, 5505296197LL, 5505296197LL, tg_cb::kWifiChangeAll, "cb_w"));
            fx.tgTransport.incomingQueue.push_back(makeTextUpd(nextUpd++, 5505296197LL, 5505296197LL, "NewApSsid"));
            fx.tgTransport.incomingQueue.push_back(makeTextUpd(nextUpd++, 5505296197LL, 5505296197LL, "NewApPass123", true, 555));
            fx.bot.update(3000UL, 1765000000UL, true);
        }
        fx.tgTransport.incomingQueue.push_back(
            makeCbUpd(nextUpd++, 5505296197LL, 5505296197LL, cb.c_str(), "cb_test"));
        fx.bot.update(5000UL, 1765000000UL, true);

        EXPECT_EQ(fx.bot.stats().unknownCallbacksRejected, 0U);
        EXPECT_EQ(fx.bot.stats().invalidCallbacksRejected, 0U);
        EXPECT_TRUE(fx.tgTransport.answeredCallbacks.size() >= 1U);
    }
}

MSCB_TEST(Telegram, UnknownAndInvalidCallbackDataRejected) {
    TgFixture fx;
    EXPECT_TRUE(fx.bot.verifyBotNow(1000UL));

    // Unknown callback
    fx.tgTransport.incomingQueue.push_back(makeCbUpd(1LL, 5505296197LL, 5505296197LL, "dead:btn", "cb_u"));
    // Empty callback (invalid)
    fx.tgTransport.incomingQueue.push_back(makeCbUpd(2LL, 5505296197LL, 5505296197LL, "", "cb_empty"));
    // > 64 bytes callback (invalid per Telegram Bot API)
    std::string tooLong(70, 'a');
    fx.tgTransport.incomingQueue.push_back(makeCbUpd(3LL, 5505296197LL, 5505296197LL, tooLong.c_str(), "cb_long"));

    fx.bot.update(3000UL, 1765000000UL, true);
    EXPECT_EQ(fx.bot.stats().unknownCallbacksRejected, 1U);
    EXPECT_EQ(fx.bot.stats().invalidCallbacksRejected, 2U);
    EXPECT_EQ(fx.tgTransport.answeredCallbacks.size(), 3U);
    EXPECT_TRUE(fx.tgTransport.answeredCallbacks[0].showAlert);
    EXPECT_TRUE(fx.tgTransport.answeredCallbacks[1].showAlert);
    EXPECT_TRUE(fx.tgTransport.answeredCallbacks[2].showAlert);
}

MSCB_TEST(Telegram, RateLimit429AndApiFailureBackoff) {
    TgFixture fx;
    EXPECT_TRUE(fx.bot.verifyBotNow(1000UL));

    // Simulate HTTP 429 retry_after = 10s
    fx.tgTransport.nextGetUpdatesRes = makeApiResult(false, 429, 429, 10, "Too Many Requests", 0);
    fx.bot.update(3000UL, 1765000000UL, true);
    EXPECT_EQ(fx.bot.stats().rateLimitHits, 1U);
    EXPECT_EQ(fx.tgTransport.observedOffsets.size(), 1U);

    // Poll inside retry_after window MUST NOT hit Telegram API
    fx.tgTransport.nextGetUpdatesRes = makeApiResult(true, 200, 0, 0, "OK", 0);
    fx.bot.update(8000UL, 1765000000UL, true);
    EXPECT_EQ(fx.tgTransport.observedOffsets.size(), 1U);

    // Poll after 10s expires resumes normally
    fx.bot.update(13500UL, 1765000000UL, true);
    EXPECT_EQ(fx.tgTransport.observedOffsets.size(), 2U);
}

MSCB_TEST(Telegram, ProtectedWifiWizardPrivateChatOnlyAndNoPasswordEcho) {
    TgFixture fx;
    EXPECT_TRUE(fx.bot.verifyBotNow(1000UL));

    // Non-private group chat attempting Change Wi-Fi MUST be rejected
    fx.tgTransport.incomingQueue.push_back(
        makeCbUpd(1LL, 5505296197LL, -10012345LL, tg_cb::kWifiChangeAll, "cb_grp", false));
    fx.bot.update(3000UL, 1765000000UL, true);
    EXPECT_TRUE(fx.tgTransport.answeredCallbacks.back().showAlert);

    // Private admin chat wizard flow: Change Wi-Fi -> SSID -> Password -> Confirm
    fx.tgTransport.incomingQueue.push_back(
        makeCbUpd(2LL, 5505296197LL, 5505296197LL, tg_cb::kWifiChangeAll, "cb_priv", true, 20));
    fx.tgTransport.incomingQueue.push_back(
        makeTextUpd(3LL, 5505296197LL, 5505296197LL, "FieldRouter_5G", true, 21));
    fx.tgTransport.incomingQueue.push_back(
        makeTextUpd(4LL, 5505296197LL, 5505296197LL, "TopSecretWifiPass!", true, 22));
    fx.bot.update(5000UL, 1765000000UL, true);

    // Password message deletion attempted best-effort
    EXPECT_EQ(fx.tgTransport.deletedMessages.size(), 1U);
    EXPECT_EQ(fx.tgTransport.deletedMessages[0].second, 22);

    // Confirm prompt MUST NOT echo the password!
    for (const auto& m : fx.tgTransport.sentMessages) {
        EXPECT_NOT_CONTAINS(m.text.c_str(), "TopSecretWifiPass!");
    }

    // Confirm & Apply -> pending verification runs via real getMe
    fx.tgTransport.incomingQueue.push_back(
        makeCbUpd(5LL, 5505296197LL, 5505296197LL, tg_cb::kWifiConfirm, "cb_ok", true, 23));
    fx.bot.update(7000UL, 1765000000UL, true);
    EXPECT_TRUE(fx.wifi.isVerifyingPending());

    fx.wifi.update(7100UL);
    fx.bot.update(9000UL, 1765000000UL, true);
    EXPECT_FALSE(fx.wifi.isVerifyingPending());
    EXPECT_STREQ(fx.wifi.snapshot().ssid, "FieldRouter_5G");
}

// ===========================================================================
// AUTOMATIC GATEWAY ONLINE & RECONNECT NOTIFICATION LIFECYCLE TESTS (A - N)
// ===========================================================================

namespace {
struct DiagCapture {
    std::vector<std::string> lines;
    static void sink(const char* tag, const char* event, const char* detail, void* ctx) {
        auto* self = static_cast<DiagCapture*>(ctx);
        if (!self) return;
        std::string s = std::string("[") + tag + "] " + event;
        if (detail && detail[0] != '\0') {
            s += std::string(" (") + detail + ")";
        }
        self->lines.push_back(s);
    }
    bool contains(const char* needle) const {
        for (const auto& l : lines) {
            if (l.find(needle) != std::string::npos) return true;
        }
        return false;
    }
};

struct AutoNotifyFixture {
    InMemoryGatewayStorage storage;
    MockWifiHal wifiHal;
    WifiManager wifi;
    WinCngCryptoBackend crypto;
    SecureChannel channel;
    MockLoraRadio radio;
    GatewayLoraManager lora;
    MockTelegramTransport tgTransport;
    TelegramBot bot;
    DiagCapture diag;

    AutoNotifyFixture(bool preRegisterAdmin = true,
                      const int64_t* admins = kAdmins,
                      size_t adminCount = 1)
        : wifi(wifiHal, storage),
          channel(crypto),
          lora(0x0001U, 0x0002U, radio, channel, storage),
          bot(tgTransport, wifi, lora, admins, adminCount, &storage) {
        setDiagnosticsSink(&DiagCapture::sink, &diag);

        if (preRegisterAdmin) {
            TelegramNotificationState st{};
            st.adminCount = 1;
            st.admins[0].userId = 5505296197LL;
            st.admins[0].chatId = 5505296197LL;
            storage.saveTelegramState(st);
        }

        uint32_t ep = 0;
        storage.incrementAndGetBootEpoch(ep);
        channel.init(kMasterKey, kSalt, 0x0001U, 0x0002U, ep, 0U);
        LoraRadioConfig cfg{};
        radio.begin(cfg);
        bot.setHardwareReadyFlags(true, true);
        bot.begin();
    }

    ~AutoNotifyFixture() {
        setDiagnosticsSink(nullptr, nullptr);
    }

    void bringOnline(uint32_t startMs, uint32_t utcSec = 1765000000UL) {
        wifiHal.nextStatus = WifiHalStatus::kConnected;
        wifi.begin(startMs, "HotspotNet", "HotspotPass123", "MSCB-GW-SETUP", "SetupPass123");
        wifi.update(startMs + 100UL);
        bot.update(startMs + 200UL, utcSec, true);
        bot.update(startMs + 200UL + MSCB_GW_ONLINE_STABILITY_MS + 100UL, utcSec + 2UL, true);
    }
};

size_t countAutoOnlineMessages(const std::vector<SentTgMessage>& msgs) {
    size_t count = 0;
    for (const auto& m : msgs) {
        if (m.text.find("GATEWAY ONLINE") != std::string::npos ||
            m.text.find("GATEWAY RECONNECTED") != std::string::npos) {
            ++count;
        }
    }
    return count;
}
} // namespace

// Test A — Initial connection
MSCB_TEST(Telegram, TestA_InitialConnectionSendsOneOnlineMenu) {
    AutoNotifyFixture fx(true);
    fx.bringOnline(1000UL);

    EXPECT_TRUE(fx.bot.isOnline());
    EXPECT_TRUE(fx.bot.availabilityState() == GatewayAvailabilityState::kTelegramOnline);
    EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kNotificationDelivered);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    const SentTgMessage& msg = fx.tgTransport.sentMessages[0];
    EXPECT_FALSE(msg.isEdit);
    EXPECT_EQ(msg.chatId, 5505296197LL);
    EXPECT_TRUE(msg.hasKeyboard);
    EXPECT_EQ(msg.keyboard.numRows, 3U);
    EXPECT_CONTAINS(msg.text.c_str(), "GATEWAY ONLINE");
    EXPECT_CONTAINS(msg.text.c_str(), "MAIN MENU");
    EXPECT_CONTAINS(msg.text.c_str(), "192.168.1.42");
    EXPECT_CONTAINS(msg.text.c_str(), "-54 dBm");
    EXPECT_CONTAINS(msg.text.c_str(), "Wi-Fi: CONNECTED");
    EXPECT_CONTAINS(msg.text.c_str(), "Telegram API: ONLINE (getMe OK)");
    EXPECT_CONTAINS(msg.text.c_str(), "Pole:");
    EXPECT_TRUE(fx.diag.contains("[GW_NET] WIFI_CONNECTED"));
    EXPECT_TRUE(fx.diag.contains("[GW_TG] TELEGRAM_VERIFYING"));
    EXPECT_TRUE(fx.diag.contains("[GW_TG] TELEGRAM_ONLINE"));
    EXPECT_TRUE(fx.diag.contains("[GW_NOTIFY] ONLINE_EVENT_CREATED"));
    EXPECT_TRUE(fx.diag.contains("[GW_NOTIFY] MENU_SEND_ATTEMPT"));
    EXPECT_TRUE(fx.diag.contains("[GW_NOTIFY] DELIVERY_CONFIRMED"));
}

// Test B — No duplicate messages
MSCB_TEST(Telegram, TestB_NoDuplicateMessagesOnRepeatedUpdateLoop) {
    AutoNotifyFixture fx(true);
    fx.bringOnline(1000UL);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    uint32_t t = 5000UL;
    for (int i = 0; i < 20; ++i) {
        fx.wifi.update(t);
        fx.bot.update(t, 1765000010UL + static_cast<uint32_t>(i), true);
        t += MSCB_TG_POLL_INTERVAL_MS;
    }
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);
    EXPECT_EQ(fx.bot.onlineSessionSeq(), 1U);
}

// Test C — Wi-Fi disconnect
MSCB_TEST(Telegram, TestC_WifiDisconnectChangesSessionOfflineOnce) {
    AutoNotifyFixture fx(true);
    fx.bringOnline(1000UL);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    fx.wifiHal.nextStatus = WifiHalStatus::kDisconnected;
    fx.wifi.update(5000UL);
    for (int i = 0; i < 5; ++i) {
        fx.bot.update(5100UL + static_cast<uint32_t>(i * 500), 1765000010UL, true);
    }

    EXPECT_FALSE(fx.bot.isOnline());
    EXPECT_FALSE(fx.bot.isBotVerified());
    EXPECT_TRUE(fx.bot.availabilityState() == GatewayAvailabilityState::kWifiDisconnected);
    EXPECT_EQ(fx.bot.stats().offlineTransitions, 1U);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U); // No fake offline/online message
    EXPECT_TRUE(fx.diag.contains("[GW_NET] WIFI_DISCONNECTED"));
}

// Test D — Reconnection
MSCB_TEST(Telegram, TestD_ReconnectionSendsOneReconnectedMenuWithOutageDuration) {
    AutoNotifyFixture fx(true);
    fx.bringOnline(1000UL);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    // Disconnect at t=5000
    fx.wifiHal.nextStatus = WifiHalStatus::kDisconnected;
    fx.wifi.update(5000UL);
    fx.bot.update(5100UL, 1765000005UL, true);
    EXPECT_FALSE(fx.bot.isOnline());

    // Restore Wi-Fi after reconnect interval (~15s) -> outage ~15s
    const uint32_t reconnMs = 5000UL + MSCB_WIFI_RECONNECT_INTERVAL_MS + 100UL;
    fx.wifiHal.nextStatus = WifiHalStatus::kConnected;
    fx.wifi.update(reconnMs);
    fx.wifi.update(reconnMs + 50UL);
    fx.bot.update(reconnMs + 100UL, 1765000020UL, true);
    // Still inside stability window -> must not notify early
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    fx.bot.update(reconnMs + 100UL + MSCB_GW_ONLINE_STABILITY_MS + 100UL, 1765000023UL, true);
    EXPECT_TRUE(fx.bot.isOnline());
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 2U);
    const SentTgMessage& reconnMsg = fx.tgTransport.sentMessages[1];
    EXPECT_CONTAINS(reconnMsg.text.c_str(), "GATEWAY RECONNECTED");
    EXPECT_CONTAINS(reconnMsg.text.c_str(), "Outage Duration:");
    EXPECT_CONTAINS(reconnMsg.text.c_str(), "MAIN MENU");
    EXPECT_TRUE(reconnMsg.hasKeyboard);
    EXPECT_TRUE(fx.diag.contains("[GW_NOTIFY] RECONNECT_EVENT_DELIVERED"));
}

// Test E — Repeated update loop after reconnection
MSCB_TEST(Telegram, TestE_RepeatedUpdateLoopAfterReconnectionNoDuplicate) {
    AutoNotifyFixture fx(true);
    fx.bringOnline(1000UL);

    fx.wifiHal.nextStatus = WifiHalStatus::kDisconnected;
    fx.wifi.update(5000UL);
    fx.bot.update(5100UL, 1765000005UL, true);

    uint32_t t = 5000UL + MSCB_WIFI_RECONNECT_INTERVAL_MS + 100UL;
    fx.wifiHal.nextStatus = WifiHalStatus::kConnected;
    fx.wifi.update(t);
    fx.wifi.update(t + 50UL);
    fx.bot.update(t + 100UL, 1765000020UL, true);
    t += 100UL + MSCB_GW_ONLINE_STABILITY_MS + 100UL;
    fx.bot.update(t, 1765000023UL, true);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 2U);

    for (int i = 0; i < 15; ++i) {
        t += MSCB_TG_POLL_INTERVAL_MS;
        fx.wifi.update(t);
        fx.bot.update(t, 1765000030UL + static_cast<uint32_t>(i), true);
    }
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 2U);
}

// Test F — Multiple reconnects (3 sessions => 3 notifications)
MSCB_TEST(Telegram, TestF_MultipleReconnectsExactlyOneNotificationPerSession) {
    AutoNotifyFixture fx(true);
    fx.bringOnline(1000UL);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    uint32_t t = 5000UL;
    for (int session = 2; session <= 3; ++session) {
        fx.wifiHal.nextStatus = WifiHalStatus::kDisconnected;
        fx.wifi.update(t);
        fx.bot.update(t + 100UL, 1765000100UL, true);
        EXPECT_FALSE(fx.bot.isOnline());

        t += MSCB_WIFI_RECONNECT_INTERVAL_MS + 100UL;
        fx.wifiHal.nextStatus = WifiHalStatus::kConnected;
        fx.wifi.update(t);
        fx.wifi.update(t + 50UL);
        fx.bot.update(t + 100UL, 1765000120UL, true);
        t += 100UL + MSCB_GW_ONLINE_STABILITY_MS + 100UL;
        fx.bot.update(t, 1765000123UL, true);
        EXPECT_TRUE(fx.bot.isOnline());
        t += 3000UL;
    }

    EXPECT_EQ(fx.bot.stats().onlineSessionsStarted, 3U);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 3U);
}

// Test G — Wi-Fi connects but Internet/NTP/IP unavailable or flapping
MSCB_TEST(Telegram, TestG_WifiConnectedWithoutInternetIpOrTimeNeverNotifies) {
    // 1. Hotspot connected without Internet (getMe TLS/DNS fails)
    {
        AutoNotifyFixture fx(true);
        fx.tgTransport.nextGetMeRes = makeApiResult(false, -1, 0, 0, "TLS_OR_NETWORK_ERR_-1", 0);
        fx.bringOnline(1000UL);
        EXPECT_FALSE(fx.bot.isOnline());
        EXPECT_FALSE(fx.bot.isBotVerified());
        EXPECT_EQ(fx.tgTransport.sentMessages.size(), 0U);
    }
    // 2. Wi-Fi connected with 0.0.0.0 IP
    {
        AutoNotifyFixture fx(true);
        fx.wifiHal.ip = "0.0.0.0";
        fx.bringOnline(1000UL);
        EXPECT_FALSE(fx.bot.isOnline());
        EXPECT_EQ(fx.tgTransport.sentMessages.size(), 0U);
    }
    // 3. System time invalid (NTP waiting)
    {
        AutoNotifyFixture fx(true);
        fx.wifiHal.nextStatus = WifiHalStatus::kConnected;
        fx.wifi.begin(1000UL, "HotspotNet", "HotspotPass123", "MSCB-GW-SETUP", "SetupPass123");
        fx.wifi.update(1100UL);
        fx.bot.update(1200UL, 0U, false);
        fx.bot.update(4000UL, 0U, false);
        EXPECT_TRUE(fx.bot.availabilityState() == GatewayAvailabilityState::kNtpWaiting);
        EXPECT_FALSE(fx.bot.isOnline());
        EXPECT_EQ(fx.tgTransport.sentMessages.size(), 0U);
    }
    // 4. Wi-Fi flapping before stability period elapses
    {
        AutoNotifyFixture fx(true);
        fx.wifiHal.nextStatus = WifiHalStatus::kConnected;
        fx.wifi.begin(1000UL, "HotspotNet", "HotspotPass123", "MSCB-GW-SETUP", "SetupPass123");
        fx.wifi.update(1100UL);
        fx.bot.update(1200UL, 1765000000UL, true);
        EXPECT_TRUE(fx.bot.availabilityState() == GatewayAvailabilityState::kTelegramVerifying);
        fx.wifiHal.nextStatus = WifiHalStatus::kDisconnected;
        fx.wifi.update(1800UL);
        fx.bot.update(1900UL, 1765000001UL, true);
        EXPECT_EQ(fx.tgTransport.sentMessages.size(), 0U);
    }
}

// Test H — Telegram TLS/network failure while Wi-Fi remains connected
MSCB_TEST(Telegram, TestH_TelegramTransportFailureTransitionsDegradedThenOffline) {
    AutoNotifyFixture fx(true);
    fx.bringOnline(1000UL);
    EXPECT_TRUE(fx.bot.isOnline());
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    // Rate limit 429 must NOT close session or mark Wi-Fi disconnected
    fx.tgTransport.nextGetUpdatesRes = makeApiResult(false, 429, 429, 2, "Too Many Requests", 0);
    fx.bot.update(6000UL, 1765000006UL, true);
    EXPECT_TRUE(fx.bot.isRateLimited(7000UL));
    EXPECT_TRUE(fx.bot.isOnline());
    EXPECT_EQ(fx.bot.stats().offlineTransitions, 0U);

    // Recover from 429 with an empty successful getUpdates
    fx.tgTransport.nextGetUpdatesRes = makeApiResult(true, 200, 0, 0, "OK", 0);
    fx.bot.update(8500UL, 1765000009UL, true);
    EXPECT_TRUE(fx.bot.isOnline());

    // Now simulate persistent TLS/network failures while Wi-Fi stays connected
    fx.tgTransport.nextGetUpdatesRes = makeApiResult(false, -1, 0, 0, "TLS_OR_NETWORK_ERR_-1", 0);
    uint32_t t = 11000UL;
    fx.bot.update(t, 1765000011UL, true); // error 1 -> DEGRADED
    EXPECT_TRUE(fx.bot.availabilityState() == GatewayAvailabilityState::kTelegramDegraded);
    EXPECT_FALSE(fx.bot.isOnline());

    t += 2000UL;
    fx.bot.update(t, 1765000013UL, true); // error 2 -> DEGRADED
    EXPECT_TRUE(fx.bot.availabilityState() == GatewayAvailabilityState::kTelegramDegraded);

    t += 4000UL;
    fx.bot.update(t, 1765000017UL, true); // error 3 (MSCB_TG_MAX_RETRIES) -> OFFLINE!
    EXPECT_TRUE(fx.bot.availabilityState() == GatewayAvailabilityState::kTelegramOffline);
    EXPECT_FALSE(fx.bot.isBotVerified());
    EXPECT_TRUE(fx.wifi.isConnected()); // Wi-Fi itself stayed connected!
    EXPECT_EQ(fx.bot.stats().offlineTransitions, 1U);
    EXPECT_TRUE(fx.diag.contains("[GW_TG] TELEGRAM_DEGRADED"));
    EXPECT_TRUE(fx.diag.contains("[GW_TG] TELEGRAM_OFFLINE"));
}

// Test I — Telegram API recovery
MSCB_TEST(Telegram, TestI_TelegramApiRecoverySendsOneReconnectNotification) {
    AutoNotifyFixture fx(true);
    fx.bringOnline(1000UL);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    fx.tgTransport.nextGetUpdatesRes = makeApiResult(false, -1, 0, 0, "TLS_OR_NETWORK_ERR_-1", 0);
    fx.bot.update(6000UL, 1765000006UL, true);
    fx.bot.update(8000UL, 1765000008UL, true);
    fx.bot.update(12000UL, 1765000012UL, true);
    EXPECT_TRUE(fx.bot.availabilityState() == GatewayAvailabilityState::kTelegramOffline);
    EXPECT_FALSE(fx.bot.isBotVerified());

    // Restore Telegram API access after backoff expires (12000 + 6000 = 18000)
    fx.tgTransport.nextGetUpdatesRes = makeApiResult(true, 200, 0, 0, "OK", 0);
    fx.tgTransport.nextGetMeRes = makeApiResult(true, 200, 0, 0, "OK", 0);
    fx.bot.update(19000UL, 1765000019UL, true);
    EXPECT_TRUE(fx.bot.isBotVerified());
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U); // Waiting stability window

    fx.bot.update(19000UL + MSCB_GW_ONLINE_STABILITY_MS + 100UL, 1765000022UL, true);
    EXPECT_TRUE(fx.bot.isOnline());
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 2U);
    EXPECT_CONTAINS(fx.tgTransport.sentMessages[1].text.c_str(), "GATEWAY RECONNECTED");
    EXPECT_CONTAINS(fx.tgTransport.sentMessages[1].text.c_str(), "MAIN MENU");
}

// Test J — sendMessage failure (5xx bounded retry, permanent 403, ambiguous outcome)
MSCB_TEST(Telegram, TestJ_SendMessageFailureTruthfulDeliveryAndBoundedRetry) {
    // 1. Transient HTTP 500 twice, then succeeds on 3rd attempt
    {
        AutoNotifyFixture fx(true);
        fx.tgTransport.nextSendRes = makeApiResult(false, 500, 500, 0, "Internal Server Error", 0);
        fx.bringOnline(1000UL);
        EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kNotificationPending);
        EXPECT_EQ(fx.tgTransport.sendMessageCalls, 1);
        EXPECT_EQ(fx.tgTransport.sentMessages.size(), 0U);

        // Attempt 2 fails after backoff (3200 + 1500 = 4700)
        fx.bot.update(4800UL, 1765000005UL, true);
        EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kNotificationPending);
        EXPECT_EQ(fx.tgTransport.sendMessageCalls, 2);

        // Attempt 3 succeeds after backoff (4800 + 3000 = 7800)
        fx.tgTransport.nextSendRes = makeApiResult(true, 200, 0, 0, "OK", 0);
        fx.bot.update(7900UL, 1765000008UL, true);
        EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kNotificationDelivered);
        EXPECT_EQ(fx.tgTransport.sendMessageCalls, 3);
        EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);
    }
    // 2. HTTP 500 exhausted across all 3 attempts -> DELIVERY_FAILED, no further retries
    {
        AutoNotifyFixture fx(true);
        fx.tgTransport.nextSendRes = makeApiResult(false, 500, 500, 0, "Internal Server Error", 0);
        fx.bringOnline(1000UL);
        fx.bot.update(4800UL, 1765000005UL, true);
        fx.bot.update(7900UL, 1765000008UL, true);
        EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kDeliveryFailed);
        EXPECT_EQ(fx.tgTransport.sendMessageCalls, 3);
        EXPECT_EQ(fx.bot.stats().notificationsFailed, 1U);
        EXPECT_EQ(fx.bot.stats().notificationsDelivered, 0U);
    }
    // 3. Permanent HTTP 403 -> fails immediately without retrying
    {
        AutoNotifyFixture fx(true);
        fx.tgTransport.nextSendRes = makeApiResult(false, 403, 403, 0, "Forbidden: bot was blocked", 0);
        fx.bringOnline(1000UL);
        EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kDeliveryFailed);
        EXPECT_TRUE(fx.bot.isOnline()); // Global Telegram API remains online
        EXPECT_EQ(fx.tgTransport.sendMessageCalls, 1);
        fx.bot.update(10000UL, 1765000010UL, true);
        EXPECT_EQ(fx.tgTransport.sendMessageCalls, 1); // No retry on permanent error
    }
    // 4. Ambiguous response (ok=true, message_id=0) -> DELIVERY_UNKNOWN, no duplicate resend
    {
        AutoNotifyFixture fx(true);
        fx.tgTransport.forceZeroMessageId = true;
        fx.bringOnline(1000UL);
        EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kDeliveryUnknown);
        EXPECT_EQ(fx.bot.stats().notificationsDelivered, 0U);
        EXPECT_EQ(fx.bot.stats().notificationsUnknown, 1U);
        EXPECT_EQ(fx.tgTransport.sendMessageCalls, 1);
        fx.bot.update(10000UL, 1765000010UL, true);
        EXPECT_EQ(fx.tgTransport.sendMessageCalls, 1); // Suppressed duplicate!
    }
}

// Test K — Telegram chat not started
MSCB_TEST(Telegram, TestK_WaitingForAdminStartWhenNoChatRegistered) {
    AutoNotifyFixture fx(false /* no pre-registered admin chat */);
    fx.bringOnline(1000UL);

    EXPECT_TRUE(fx.bot.isOnline());
    EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kWaitingForAdminStart);
    EXPECT_EQ(fx.tgTransport.sendMessageCalls, 0);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 0U);
    EXPECT_TRUE(fx.diag.contains("[GW_NOTIFY] WAITING_FOR_ADMIN_START"));

    // Admin opens bot and sends /start once -> registers chat and sends Main Menu
    fx.tgTransport.incomingQueue.push_back(makeTextUpd(1LL, 5505296197LL, 5505296197LL, "/start", true, 10));
    fx.bot.update(5000UL, 1765000005UL, true);

    EXPECT_EQ(fx.bot.registeredAdminCount(), 1U);
    EXPECT_EQ(fx.bot.registeredAdminChatId(0), 5505296197LL);
    EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kNotificationDelivered);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);

    // Subsequent update() must not send duplicate menu
    fx.bot.update(8000UL, 1765000008UL, true);
    EXPECT_EQ(fx.tgTransport.sentMessages.size(), 1U);
}

// Test L — Unauthorized chat & group chat never register
MSCB_TEST(Telegram, TestL_UnauthorizedAndGroupStartNeverRegisterRecipient) {
    AutoNotifyFixture fx(false);
    fx.bringOnline(1000UL);

    // Unauthorized private /start AND authorized admin /start inside a group chat
    fx.tgTransport.incomingQueue.push_back(makeTextUpd(1LL, 888888LL, 888888LL, "/start", true, 10));
    fx.tgTransport.incomingQueue.push_back(makeTextUpd(2LL, 5505296197LL, -100999888LL, "/start", false, 11));
    fx.bot.update(5000UL, 1765000005UL, true);

    EXPECT_EQ(fx.bot.registeredAdminCount(), 0U);
    EXPECT_TRUE(fx.bot.notifyState() == OnlineNotifyState::kWaitingForAdminStart);
    EXPECT_EQ(countAutoOnlineMessages(fx.tgTransport.sentMessages), 0U);
}

// Test M — Registered chat survives reboot (+ multi-admin)
MSCB_TEST(Telegram, TestM_RegisteredAdminChatSurvivesRebootAndAutoNotifies) {
    InMemoryGatewayStorage sharedStorage;
    const int64_t twoAdmins[] = { 5505296197LL, 7700112233LL };

    // Boot 1: Both authorized admins send /start in private chats
    {
        MockWifiHal wifiHal;
        WifiManager wifi(wifiHal, sharedStorage);
        WinCngCryptoBackend crypto;
        SecureChannel channel(crypto);
        MockLoraRadio radio;
        GatewayLoraManager lora(0x0001U, 0x0002U, radio, channel, sharedStorage);
        MockTelegramTransport tg;
        TelegramBot bot(tg, wifi, lora, twoAdmins, 2, &sharedStorage);

        wifiHal.nextStatus = WifiHalStatus::kConnected;
        wifi.begin(100UL, "HotspotNet", "HotspotPass123", "MSCB-GW-SETUP", "SetupPass123");
        wifi.update(200UL);
        uint32_t ep = 0;
        sharedStorage.incrementAndGetBootEpoch(ep);
        channel.init(kMasterKey, kSalt, 0x0001U, 0x0002U, ep, 0U);
        LoraRadioConfig cfg{};
        radio.begin(cfg);
        bot.setHardwareReadyFlags(true, true);
        bot.begin();

        bot.update(300UL, 1765000000UL, true);
        bot.update(3000UL, 1765000003UL, true);
        tg.incomingQueue.push_back(makeTextUpd(1LL, 5505296197LL, 5505296197LL, "/start", true, 10));
        tg.incomingQueue.push_back(makeTextUpd(2LL, 7700112233LL, 7700112233LL, "/start", true, 11));
        bot.update(5000UL, 1765000005UL, true);
        EXPECT_EQ(bot.registeredAdminCount(), 2U);
    }

    // Boot 2: Fresh Gateway objects using the same persisted storage (NO /start sent!)
    {
        MockWifiHal wifiHal;
        WifiManager wifi(wifiHal, sharedStorage);
        WinCngCryptoBackend crypto;
        SecureChannel channel(crypto);
        MockLoraRadio radio;
        GatewayLoraManager lora(0x0001U, 0x0002U, radio, channel, sharedStorage);
        MockTelegramTransport tg;
        TelegramBot bot(tg, wifi, lora, twoAdmins, 2, &sharedStorage);

        wifiHal.nextStatus = WifiHalStatus::kConnected;
        wifi.begin(100UL, "HotspotNet", "HotspotPass123", "MSCB-GW-SETUP", "SetupPass123");
        wifi.update(200UL);
        uint32_t ep = 0;
        sharedStorage.incrementAndGetBootEpoch(ep);
        channel.init(kMasterKey, kSalt, 0x0001U, 0x0002U, ep, 0U);
        LoraRadioConfig cfg{};
        radio.begin(cfg);
        bot.setHardwareReadyFlags(true, true);
        bot.begin();

        EXPECT_EQ(bot.registeredAdminCount(), 2U);
        bot.update(300UL, 1765000100UL, true);
        bot.update(3000UL, 1765000103UL, true);

        EXPECT_TRUE(bot.isOnline());
        EXPECT_EQ(tg.sentMessages.size(), 2U);
        EXPECT_EQ(tg.sentMessages[0].chatId, 5505296197LL);
        EXPECT_EQ(tg.sentMessages[1].chatId, 7700112233LL);
        EXPECT_CONTAINS(tg.sentMessages[0].text.c_str(), "GATEWAY ONLINE");
        EXPECT_CONTAINS(tg.sentMessages[1].text.c_str(), "GATEWAY ONLINE");
    }
}

// Test N — Wi-Fi credential replacement (commit & rollback without duplicate auto-online)
MSCB_TEST(Telegram, TestN_WifiReplacementCommitAndRollbackNoDuplicateOnlineNotify) {
    // 1. Successful replacement commit
    {
        AutoNotifyFixture fx(true);
        fx.wifiHal.statusBySsid["GoodNet"] = WifiHalStatus::kConnected;
        fx.wifiHal.statusBySsid["NewNet"] = WifiHalStatus::kConnected;
        fx.wifiHal.nextStatus = WifiHalStatus::kConnected;
        fx.wifi.begin(1000UL, "GoodNet", "GoodPass123", "MSCB-GW-SETUP", "SetupPass123");
        fx.wifi.update(1100UL);
        fx.bot.update(1200UL, 1765000000UL, true);
        fx.bot.update(1200UL + MSCB_GW_ONLINE_STABILITY_MS + 100UL, 1765000003UL, true);
        EXPECT_EQ(countAutoOnlineMessages(fx.tgTransport.sentMessages), 1U);

        // Wizard -> Confirm NewNet
        fx.tgTransport.incomingQueue.push_back(makeCbUpd(1LL, 5505296197LL, 5505296197LL, tg_cb::kWifiChangeAll, "c1", true, 20));
        fx.tgTransport.incomingQueue.push_back(makeTextUpd(2LL, 5505296197LL, 5505296197LL, "NewNet", true, 21));
        fx.tgTransport.incomingQueue.push_back(makeTextUpd(3LL, 5505296197LL, 5505296197LL, "NewPass123", true, 22));
        fx.bot.update(5000UL, 1765000005UL, true);
        fx.tgTransport.incomingQueue.push_back(makeCbUpd(4LL, 5505296197LL, 5505296197LL, tg_cb::kWifiConfirm, "c2", true, 23));
        fx.bot.update(7000UL, 1765000007UL, true);
        EXPECT_TRUE(fx.wifi.isVerifyingPending());

        fx.wifi.update(7100UL);
        fx.bot.update(9000UL, 1765000009UL, true);
        fx.bot.update(12000UL, 1765000012UL, true);

        EXPECT_STREQ(fx.wifi.snapshot().ssid, "NewNet");
        EXPECT_CONTAINS(fx.tgTransport.sentMessages.back().text.c_str(), "committed");
        EXPECT_EQ(countAutoOnlineMessages(fx.tgTransport.sentMessages), 1U);
    }

    // 2. Failed replacement rollback to GoodNet
    {
        AutoNotifyFixture fx(true);
        fx.wifiHal.statusBySsid["GoodNet"] = WifiHalStatus::kConnected;
        fx.wifiHal.statusBySsid["BadNet"] = WifiHalStatus::kAuthFailed;
        fx.wifiHal.nextStatus = WifiHalStatus::kConnected;
        fx.wifi.begin(1000UL, "GoodNet", "GoodPass123", "MSCB-GW-SETUP", "SetupPass123");
        fx.wifi.update(1100UL);
        fx.bot.update(1200UL, 1765000000UL, true);
        fx.bot.update(1200UL + MSCB_GW_ONLINE_STABILITY_MS + 100UL, 1765000003UL, true);
        EXPECT_EQ(countAutoOnlineMessages(fx.tgTransport.sentMessages), 1U);

        fx.tgTransport.incomingQueue.push_back(makeCbUpd(1LL, 5505296197LL, 5505296197LL, tg_cb::kWifiChangeAll, "c1", true, 20));
        fx.tgTransport.incomingQueue.push_back(makeTextUpd(2LL, 5505296197LL, 5505296197LL, "BadNet", true, 21));
        fx.tgTransport.incomingQueue.push_back(makeTextUpd(3LL, 5505296197LL, 5505296197LL, "WrongPass123", true, 22));
        fx.bot.update(5000UL, 1765000005UL, true);
        fx.tgTransport.incomingQueue.push_back(makeCbUpd(4LL, 5505296197LL, 5505296197LL, tg_cb::kWifiConfirm, "c2", true, 23));
        fx.bot.update(7000UL, 1765000007UL, true);

        fx.wifi.update(7100UL); // AuthFailed -> rolls back to GoodNet (kConnecting)
        fx.bot.update(7200UL, 1765000007UL, true);
        fx.wifi.update(7300UL); // GoodNet connects
        fx.bot.update(9000UL, 1765000009UL, true);
        fx.bot.update(12000UL, 1765000012UL, true);

        EXPECT_STREQ(fx.wifi.snapshot().ssid, "GoodNet");
        EXPECT_CONTAINS(fx.tgTransport.sentMessages.back().text.c_str(), "Rolled back");
        EXPECT_EQ(countAutoOnlineMessages(fx.tgTransport.sentMessages), 1U);
    }
}
