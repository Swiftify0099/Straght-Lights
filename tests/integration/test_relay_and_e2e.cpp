#include "../native/test_harness.h"
#include "../native/mocks.h"
#include "../native/win_cng_crypto.h"
#include "relay/relay_driver.h"
#include "feedback/feedback_interface.h"
#include "lora/pole_command_processor.h"
#include "lora/gateway_lora_manager.h"
#include "telegram/telegram_bot.h"
#include "config/build_config.h"
#include "config/board_pins.h"
#include <string.h>

using namespace mscb::pole;
using namespace mscb::gateway;
using namespace mscb::protocol;
using namespace mscb::security;
using namespace mscb::test;

namespace {
const int64_t kAdmins[] = { 5505296197LL };
const uint8_t kMasterKey[32] = {
    0xA1,0xB2,0xC3,0xD4,0xE5,0xF6,0x07,0x18,0x29,0x3A,0x4B,0x5C,0x6D,0x7E,0x8F,0x90,
    0x01,0x12,0x23,0x34,0x45,0x56,0x67,0x78,0x89,0x9A,0xAB,0xBC,0xCD,0xDE,0xEF,0xF1
};
const uint8_t kSalt[16] = {15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0};

struct E2EFixture {
    WinCngCryptoBackend crypto;
    InMemoryGatewayStorage gwStorage;
    InMemoryPoleStorage poleStorage;
    MockWifiHal wifiHal;
    WifiManager wifi;
    MockTelegramTransport tgTransport;
    MockGpioHal gpioHal;
    UnconfiguredFeedbackProvider feedback;
    RelayDriver relay;
    SecureChannel gwChannel;
    SecureChannel poleChannel;
    MockLoraRadio gwRadio;
    MockLoraRadio poleRadio;
    GatewayLoraManager gwLora;
    PoleCommandProcessor poleProc;
    TelegramBot bot;

    explicit E2EFixture(bool safetyLocked)
        : wifi(wifiHal, gwStorage),
          relay(gpioHal, mscb::pins::PolePins::relay, safetyLocked),
          gwChannel(crypto),
          poleChannel(crypto),
          gwLora(0x0001U, 0x0002U, gwRadio, gwChannel, gwStorage),
          poleProc(0x0002U, 0x0001U, poleRadio, poleChannel, relay, feedback, poleStorage),
          bot(tgTransport, wifi, gwLora, kAdmins, 1) {
        relay.initSafeOff();
        wifiHal.nextStatus = WifiHalStatus::kConnected;
        wifi.begin(100UL, "PoleNet", "PolePass123", "MSCB-GW-SETUP", "SetupPass123");
        wifi.update(200UL);

        uint32_t gwEp = 0, poleEp = 0;
        gwStorage.incrementAndGetBootEpoch(gwEp);
        poleStorage.incrementAndGetBootEpoch(poleEp);
        gwChannel.init(kMasterKey, kSalt, 0x0001U, 0x0002U, gwEp, 0U);
        poleChannel.init(kMasterKey, kSalt, 0x0002U, 0x0001U, poleEp, 0U);

        LoraRadioConfig cfg{};
        gwRadio.begin(cfg);
        poleRadio.begin(cfg);
        gwRadio.peer = &poleRadio;
        poleRadio.peer = &gwRadio;

        bot.setHardwareReadyFlags(true, true);
        bot.verifyBotNow(500UL);
    }

    void stepBoth(uint32_t nowMs, uint32_t utcSec = 1765000000UL) {
        CompletedLoraResult res{};
        if (gwLora.update(nowMs, utcSec, res)) {
            bot.onLoraCommandCompleted(res, nowMs, utcSec);
        }
        poleProc.pollAndProcess();
        if (gwLora.update(nowMs + 10UL, utcSec, res)) {
            bot.onLoraCommandCompleted(res, nowMs + 10UL, utcSec);
        }
    }

    void injectTelegramCallback(int64_t updId, const char* cbData, int32_t msgId = 200) {
        TelegramUpdate u{};
        u.updateId = updId;
        u.type = TelegramUpdateType::kCallbackQuery;
        u.fromUserId = 5505296197LL;
        u.chatId = 5505296197LL;
        u.messageId = msgId;
        u.isPrivateChat = true;
        snprintf(u.callbackQueryId, sizeof(u.callbackQueryId), "cb_%ld", static_cast<long>(updId));
        snprintf(u.text, sizeof(u.text), "%s", cbData);
        tgTransport.incomingQueue.push_back(u);
    }
};
} // namespace

// ===========================================================================
// RELAY DRIVER & SAFETY TESTS
// ===========================================================================
MSCB_TEST(Relay, StartupOffAndProductionSafetyLockEnforced) {
    MockGpioHal gpio;
    // Production default: MSCB_RELAYS_LOCKED_DISABLED == 1
    RelayDriver prodRelay(gpio);
    EXPECT_TRUE(prodRelay.isSafetyLocked());
    prodRelay.initSafeOff();
    EXPECT_EQ(gpio.levels[26], 1); // Active LOW => HIGH = OFF

    // Production safety lock MUST refuse ON actuation and keep GPIO26 HIGH (OFF)
    RelayActionOutcome onOut = prodRelay.turnOn();
    EXPECT_TRUE(onOut.execResult == ExecResult::kBlockedBySafetyLock);
    EXPECT_TRUE(onOut.errorCode == ErrorCode::kSafetyLocked);
    EXPECT_FALSE(onOut.outputApplied);
    EXPECT_EQ(gpio.levels[26], 1);
    EXPECT_FALSE(prodRelay.isCommandedOn());

    // OFF remains allowed & safe
    RelayActionOutcome offOut = prodRelay.turnOff();
    EXPECT_EQ(gpio.levels[26], 1);
    EXPECT_TRUE(offOut.outputApplied);
}

MSCB_TEST(Relay, ActiveLowOnOffAndIdempotencyWithBenchUnlock) {
    MockGpioHal gpio;
    RelayDriver benchRelay(gpio, 26, false /* explicit test/bench unlock */);
    benchRelay.initSafeOff();
    EXPECT_EQ(gpio.levels[26], 1); // HIGH = OFF

    // First ON -> LOW
    RelayActionOutcome r1 = benchRelay.turnOn();
    EXPECT_TRUE(r1.execResult == ExecResult::kSuccess);
    EXPECT_TRUE(r1.outputState == GpioOutputState::kOnLow);
    EXPECT_TRUE(r1.readbackState == GpioReadbackState::kLowOn);
    EXPECT_TRUE(r1.outputApplied);
    EXPECT_EQ(gpio.levels[26], 0); // LOW = ON

    // Repeated ON -> idempotent noop, stays LOW
    RelayActionOutcome r2 = benchRelay.turnOn();
    EXPECT_TRUE(r2.execResult == ExecResult::kIdempotentNoop);
    EXPECT_EQ(gpio.levels[26], 0);

    // First OFF -> HIGH
    RelayActionOutcome r3 = benchRelay.turnOff();
    EXPECT_TRUE(r3.execResult == ExecResult::kSuccess);
    EXPECT_TRUE(r3.outputState == GpioOutputState::kOffHigh);
    EXPECT_TRUE(r3.readbackState == GpioReadbackState::kHighOff);
    EXPECT_EQ(gpio.levels[26], 1); // HIGH = OFF

    // Repeated OFF -> idempotent noop, stays HIGH
    RelayActionOutcome r4 = benchRelay.turnOff();
    EXPECT_TRUE(r4.execResult == ExecResult::kIdempotentNoop);
    EXPECT_EQ(gpio.levels[26], 1);
}

MSCB_TEST(Relay, InvalidUnauthorizedAndDuplicatePacketsNeverToggleRelay) {
    E2EFixture fx(false);
    const size_t initialWrites = fx.gpioHal.writeHistory.size();

    // 1. Corrupted / garbage packet on Pole radio MUST NEVER touch GPIO26
    uint8_t garbage[44];
    memset(garbage, 0xAA, sizeof(garbage));
    EXPECT_FALSE(fx.poleProc.handleIncomingFrame(garbage, sizeof(garbage)));
    EXPECT_EQ(fx.gpioHal.writeHistory.size(), initialWrites);
    EXPECT_EQ(fx.gpioHal.levels[26], 1); // Still OFF

    // 2. Wrong-key packet MUST NEVER touch GPIO26
    SecureChannel attacker(fx.crypto);
    const uint8_t wrongKey[32] = {0x99};
    attacker.init(wrongKey, kSalt, 0x0001U, 0x0002U, 1U, 0U);
    CommandPayload cmd{888UL, CommandCode::kLightOn, 0, 0, 0};
    uint8_t pt[kCommandPayloadSize]{};
    encodeCommandPayload(cmd, pt, sizeof(pt));
    uint8_t badFrame[kMaxFrameSize]{};
    size_t badLen = 0;
    attacker.protectFrame(MsgType::kCommand, pt, sizeof(pt), badFrame, sizeof(badFrame), badLen);
    EXPECT_FALSE(fx.poleProc.handleIncomingFrame(badFrame, badLen));
    EXPECT_EQ(fx.gpioHal.writeHistory.size(), initialWrites);
    EXPECT_EQ(fx.gpioHal.levels[26], 1);

    // 3. Duplicate commandId sent with a fresh valid seqNum MUST NOT re-actuate relay!
    uint8_t f1[kMaxFrameSize]{}, f2[kMaxFrameSize]{};
    size_t l1 = 0, l2 = 0;
    CommandPayload onCmd{9001UL, CommandCode::kLightOn, 0, 0, 0};
    encodeCommandPayload(onCmd, pt, sizeof(pt));
    fx.gwChannel.protectFrame(MsgType::kCommand, pt, sizeof(pt), f1, sizeof(f1), l1);
    fx.gwChannel.protectFrame(MsgType::kCommand, pt, sizeof(pt), f2, sizeof(f2), l2);

    EXPECT_TRUE(fx.poleProc.handleIncomingFrame(f1, l1));
    EXPECT_EQ(fx.gpioHal.levels[26], 0); // ON
    const size_t writesAfterFirstOn = fx.gpioHal.writeHistory.size();

    // Now duplicate commandId arrives -> cached ACK sent, GPIO26 NOT written again!
    EXPECT_TRUE(fx.poleProc.handleIncomingFrame(f2, l2));
    EXPECT_EQ(fx.poleProc.stats().duplicateCommands, 1U);
    EXPECT_EQ(fx.gpioHal.writeHistory.size(), writesAfterFirstOn);
    EXPECT_EQ(fx.gpioHal.levels[26], 0);
}

// ===========================================================================
// END-TO-END PIPELINE TESTS
// ===========================================================================
MSCB_TEST(E2E, FullPipelineLightOnAndLightOffWithTruthfulFeedback) {
    E2EFixture fx(false /* bench unlocked to verify full GPIO26 LOW/HIGH path */);

    // Step 1: Telegram LIGHT ON
    fx.injectTelegramCallback(1LL, tg_cb::kLightOn, 200);
    fx.bot.update(2000UL, 1765000000UL, true);

    // Prompt callback acknowledgement sent immediately, queued state shown, NOT fake success yet!
    EXPECT_EQ(fx.tgTransport.answeredCallbacks.size(), 1U);
    EXPECT_TRUE(fx.gwLora.isBusy());
    EXPECT_CONTAINS(fx.tgTransport.sentMessages.back().text.c_str(), "COMMAND_QUEUED");
    EXPECT_NOT_CONTAINS(fx.tgTransport.sentMessages.back().text.c_str(), "ACK RECEIVED");

    // Step 2: Drive Gateway TX -> Pole RX/GPIO26/ACK TX -> Gateway ACK RX -> Telegram edit
    fx.stepBoth(2050UL);

    EXPECT_FALSE(fx.gwLora.isBusy());
    EXPECT_EQ(fx.gpioHal.levels[26], 0); // GPIO26 LOW = ON
    EXPECT_EQ(fx.poleProc.stats().acksSent, 1U);
    EXPECT_EQ(fx.gwLora.linkSnapshot(2100UL).validAckCount, 1U);
    EXPECT_TRUE(fx.gwLora.linkSnapshot(2100UL).online);

    const std::string& onMsg = fx.tgTransport.sentMessages.back().text;
    EXPECT_CONTAINS(onMsg.c_str(), "GPIO_OUTPUT_APPLIED");
    EXPECT_CONTAINS(onMsg.c_str(), "GPIO26 LOW (ON)");
    EXPECT_CONTAINS(onMsg.c_str(), "NOT CONFIGURED");
    EXPECT_CONTAINS(onMsg.c_str(), "Actual lamp/load state is NOT VERIFIED");
    EXPECT_NOT_CONTAINS(onMsg.c_str(), "LIGHT CONFIRMED ON");

    // Step 3: Telegram LIGHT OFF
    fx.injectTelegramCallback(2LL, tg_cb::kLightOff, 200);
    fx.bot.update(4000UL, 1765000010UL, true);
    fx.stepBoth(4050UL, 1765000010UL);

    EXPECT_EQ(fx.gpioHal.levels[26], 1); // GPIO26 HIGH = OFF
    const std::string& offMsg = fx.tgTransport.sentMessages.back().text;
    EXPECT_CONTAINS(offMsg.c_str(), "GPIO26 HIGH (OFF)");
    EXPECT_CONTAINS(offMsg.c_str(), "NOT VERIFIED");
}

MSCB_TEST(E2E, ProductionSafetyLockReportsBlockedTruthfullyOverE2E) {
    E2EFixture fx(true /* MSCB_RELAYS_LOCKED_DISABLED=1 */);

    fx.injectTelegramCallback(1LL, tg_cb::kLightOn, 300);
    fx.bot.update(2000UL, 1765000000UL, true);
    fx.stepBoth(2050UL);

    // Relay MUST stay OFF (HIGH) and Telegram MUST report COMMAND_FAILED + safety lock!
    EXPECT_EQ(fx.gpioHal.levels[26], 1);
    const std::string& msg = fx.tgTransport.sentMessages.back().text;
    EXPECT_CONTAINS(msg.c_str(), "COMMAND_FAILED");
    EXPECT_CONTAINS(msg.c_str(), "MSCB_RELAYS_LOCKED_DISABLED=1");
}

MSCB_TEST(E2E, PoleDisconnectedAndAckTimeoutReportsUnknownNeverFakeSuccess) {
    E2EFixture fx(false);
    fx.poleRadio.initialized = false; // Pole disconnected / offline

    fx.injectTelegramCallback(1LL, tg_cb::kLightOn, 400);
    fx.bot.update(2000UL, 1765000000UL, true);

    uint32_t t = 2050UL;
    CompletedLoraResult res{};
    bool completed = false;
    for (int step = 0; step < 30; ++step) {
        if (fx.gwLora.update(t, 1765000000UL, res)) {
            fx.bot.onLoraCommandCompleted(res, t, 1765000000UL);
            completed = true;
            break;
        }
        t += 1000UL;
    }

    EXPECT_TRUE(completed);
    EXPECT_TRUE(res.finalState == ResponseState::kAckTimeout);
    EXPECT_FALSE(res.hasAck);
    // Retried 1 initial + MSCB_LORA_MAX_RETRIES(2) = 3 TX attempts
    EXPECT_EQ(fx.gwRadio.txLog.size(), 3U);

    const std::string& msg = fx.tgTransport.sentMessages.back().text;
    EXPECT_CONTAINS(msg.c_str(), "ACK_TIMEOUT");
    EXPECT_CONTAINS(msg.c_str(), "Pole did not acknowledge the command. Actual relay/load state is UNKNOWN.");
    EXPECT_NOT_CONTAINS(msg.c_str(), "ACK RECEIVED");
}

MSCB_TEST(E2E, LostFirstPacketRecoversOnRetryWithoutDoubleActuation) {
    E2EFixture fx(false);
    fx.gwRadio.dropNextTxCount = 1; // Drop first attempt over RF

    fx.injectTelegramCallback(1LL, tg_cb::kLightOn, 500);
    fx.bot.update(2000UL, 1765000000UL, true);

    // Attempt 1 dropped
    fx.stepBoth(2050UL);
    EXPECT_TRUE(fx.gwLora.isBusy());
    EXPECT_EQ(fx.gpioHal.levels[26], 1); // Still OFF

    // Advance past ACK_TIMEOUT -> Attempt 2 succeeds
    fx.stepBoth(2050UL + MSCB_LORA_ACK_TIMEOUT_MS + 10UL);
    EXPECT_FALSE(fx.gwLora.isBusy());
    EXPECT_EQ(fx.gpioHal.levels[26], 0); // Now ON
    EXPECT_EQ(fx.gwLora.linkSnapshot(8000UL).validAckCount, 1U);
    EXPECT_CONTAINS(fx.tgTransport.sentMessages.back().text.c_str(), "GPIO_OUTPUT_APPLIED");
}

MSCB_TEST(E2E, InvalidAckAndSpoofedPoleAckRejected) {
    E2EFixture fx(false);
    fx.injectTelegramCallback(1LL, tg_cb::kLightOn, 600);
    fx.bot.update(2000UL, 1765000000UL, true);
    CompletedLoraResult res{};
    fx.gwLora.update(2050UL, 1765000000UL, res); // TX attempt 1

    // Inject tampered ACK into gwRadio RX
    fx.poleRadio.corruptNextTx = true;
    fx.poleProc.pollAndProcess();
    EXPECT_FALSE(fx.gwLora.update(2100UL, 1765000000UL, res));
    EXPECT_TRUE(fx.gwLora.isBusy()); // Tampered ACK rejected!
    EXPECT_EQ(fx.gwLora.linkSnapshot(2100UL).invalidAckCount, 1U);
}

MSCB_TEST(E2E, GatewayAndPoleRestartsMaintainSafeReplayAndRelayState) {
    E2EFixture fx(false);

    // Turn ON before restart
    fx.injectTelegramCallback(1LL, tg_cb::kLightOn, 700);
    fx.bot.update(2000UL, 1765000000UL, true);
    fx.stepBoth(2050UL);
    EXPECT_EQ(fx.gpioHal.levels[26], 0);

    // Capture pre-restart Gateway frame
    const auto oldGwFrame = fx.gwRadio.txLog.front();

    // Pole restarts -> GPIO26 MUST return to HIGH (OFF) immediately, bootEpoch increments!
    uint32_t newPoleEp = 0;
    fx.poleStorage.incrementAndGetBootEpoch(newPoleEp);
    uint32_t polePeerMin = 0;
    fx.poleStorage.getPeerMinEpoch(0x0001U, polePeerMin);
    RelayDriver restartedRelay(fx.gpioHal, 26, false);
    restartedRelay.initSafeOff();
    EXPECT_EQ(fx.gpioHal.levels[26], 1); // OFF after restart!

    SecureChannel restartedPoleCh(fx.crypto);
    restartedPoleCh.init(kMasterKey, kSalt, 0x0002U, 0x0001U, newPoleEp, polePeerMin);
    PoleCommandProcessor restartedPoleProc(
        0x0002U, 0x0001U, fx.poleRadio, restartedPoleCh, restartedRelay, fx.feedback, fx.poleStorage);

    // Gateway restarts -> bootEpoch increments!
    uint32_t newGwEp = 0;
    fx.gwStorage.incrementAndGetBootEpoch(newGwEp);
    uint32_t gwPeerMin = 0;
    fx.gwStorage.getPeerMinEpoch(0x0002U, gwPeerMin);
    SecureChannel restartedGwCh(fx.crypto);
    restartedGwCh.init(kMasterKey, kSalt, 0x0001U, 0x0002U, newGwEp, gwPeerMin);
    GatewayLoraManager restartedGwLora(0x0001U, 0x0002U, fx.gwRadio, restartedGwCh, fx.gwStorage);

    // New command after both restarted succeeds!
    CompletedLoraResult res{};
    EXPECT_TRUE(restartedGwLora.enqueueCommand(CommandCode::kLightOn, 5505296197LL, 701, 10000UL, 1765000100UL));
    restartedGwLora.update(10050UL, 1765000100UL, res);
    EXPECT_TRUE(restartedPoleProc.pollAndProcess());
    EXPECT_TRUE(restartedGwLora.update(10060UL, 1765000100UL, res));
    EXPECT_TRUE(res.hasAck);
    EXPECT_EQ(fx.gpioHal.levels[26], 0);

    // Old pre-restart Gateway frame replayed to restarted Pole MUST be rejected!
    EXPECT_FALSE(restartedPoleProc.handleIncomingFrame(oldGwFrame.data(), oldGwFrame.size()));
}
