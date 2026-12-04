#include "../native/test_harness.h"
#include "../native/mocks.h"
#include "../native/win_cng_crypto.h"
#include "telegram/telegram_bot.h"
#include "telegram/telegram_ui.h"
#include "config/build_config.h"
#include <set>
#include <string>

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
