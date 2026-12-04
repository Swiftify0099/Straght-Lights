#pragma once
/**
 * @file mocks.h
 * @brief Deterministic test-only mocks (never compiled into production firmware).
 */

#include "storage/gateway_storage.h"
#include "storage/pole_storage.h"
#include "wifi/wifi_manager.h"
#include "telegram/telegram_protocol.h"
#include "relay/relay_driver.h"
#include "protocol/lora_radio.h"
#include <vector>
#include <string>
#include <map>
#include <deque>
#include <string.h>

namespace mscb {
namespace test {

class InMemoryGatewayStorage final : public mscb::gateway::IGatewayStorage {
public:
    bool failBootEpochWrite = false;
    uint32_t bootEpoch = 0;
    std::map<uint16_t, uint32_t> peerEpochs;
    mscb::gateway::WifiCredentials activeWifi{};
    mscb::gateway::WifiCredentials pendingWifi{};
    bool hasPending = false;
    std::string setupPin = "123456";
    mscb::gateway::TelegramNotificationState tgState{};
    bool hasTgState = false;
    uint32_t tgStateSaves = 0;

    bool begin() override { return true; }

    bool incrementAndGetBootEpoch(uint32_t& outEpoch) override {
        if (failBootEpochWrite) {
            return false;
        }
        ++bootEpoch;
        outEpoch = bootEpoch;
        return true;
    }

    bool getPeerMinEpoch(uint16_t peerId, uint32_t& outEpoch) override {
        auto it = peerEpochs.find(peerId);
        outEpoch = (it != peerEpochs.end()) ? it->second : 0U;
        return true;
    }

    bool setPeerMinEpoch(uint16_t peerId, uint32_t epoch) override {
        peerEpochs[peerId] = epoch;
        return true;
    }

    bool loadActiveWifi(mscb::gateway::WifiCredentials& outCreds) override {
        if (!activeWifi.valid) {
            return false;
        }
        outCreds = activeWifi;
        return true;
    }

    bool saveActiveWifi(const mscb::gateway::WifiCredentials& creds) override {
        activeWifi = creds;
        return true;
    }

    bool loadPendingWifi(mscb::gateway::WifiCredentials& outCreds) override {
        if (!hasPending) {
            return false;
        }
        outCreds = pendingWifi;
        return true;
    }

    bool savePendingWifi(const mscb::gateway::WifiCredentials& creds) override {
        pendingWifi = creds;
        hasPending = true;
        return true;
    }

    bool clearPendingWifi() override {
        pendingWifi.wipe();
        hasPending = false;
        return true;
    }

    bool loadSetupPin(char* outPin, size_t maxLen) override {
        if (setupPin.size() >= maxLen) {
            return false;
        }
        memcpy(outPin, setupPin.c_str(), setupPin.size() + 1);
        return true;
    }

    bool loadTelegramState(mscb::gateway::TelegramNotificationState& outState) override {
        if (!hasTgState) {
            return false;
        }
        outState = tgState;
        return true;
    }

    bool saveTelegramState(const mscb::gateway::TelegramNotificationState& state) override {
        tgState = state;
        hasTgState = true;
        ++tgStateSaves;
        return true;
    }
};

class InMemoryPoleStorage final : public mscb::pole::IPoleStorage {
public:
    uint32_t bootEpoch = 0;
    std::map<uint16_t, uint32_t> peerEpochs;

    bool begin() override { return true; }

    bool incrementAndGetBootEpoch(uint32_t& outEpoch) override {
        ++bootEpoch;
        outEpoch = bootEpoch;
        return true;
    }

    bool getPeerMinEpoch(uint16_t peerId, uint32_t& outEpoch) override {
        auto it = peerEpochs.find(peerId);
        outEpoch = (it != peerEpochs.end()) ? it->second : 0U;
        return true;
    }

    bool setPeerMinEpoch(uint16_t peerId, uint32_t epoch) override {
        peerEpochs[peerId] = epoch;
        return true;
    }
};

class MockWifiHal final : public mscb::gateway::IWifiHal {
public:
    std::string lastSsid;
    std::string lastPassword;
    mscb::gateway::WifiHalStatus nextStatus = mscb::gateway::WifiHalStatus::kConnected;
    int32_t rssi = -54;
    std::string ip = "192.168.1.42";
    bool portalStarted = false;
    int beginCalls = 0;

    // Optional per-SSID scripted outcome for rollback/replacement tests
    std::map<std::string, mscb::gateway::WifiHalStatus> statusBySsid;

    bool beginStation(const char* ssid, const char* password) override {
        ++beginCalls;
        lastSsid = ssid ? ssid : "";
        lastPassword = password ? password : "";
        return true;
    }

    void disconnectStation() override {}

    mscb::gateway::WifiHalStatus pollStatus() override {
        auto it = statusBySsid.find(lastSsid);
        if (it != statusBySsid.end()) {
            return it->second;
        }
        return nextStatus;
    }

    int32_t getRssiDbm() const override { return rssi; }

    bool getIpAddress(char* outIp, size_t maxLen) const override {
        if (ip.size() >= maxLen) {
            return false;
        }
        memcpy(outIp, ip.c_str(), ip.size() + 1);
        return true;
    }

    bool startSetupPortal(const char*, const char*) override {
        portalStarted = true;
        return true;
    }

    void stopSetupPortal() override {
        portalStarted = false;
    }
};

struct SentTgMessage {
    bool isEdit = false;
    int64_t chatId = 0;
    int32_t messageId = 0;
    std::string text;
    bool hasKeyboard = false;
    mscb::gateway::InlineKeyboard keyboard{};
};

struct AnsweredCallback {
    std::string callbackId;
    std::string text;
    bool showAlert = false;
};

inline mscb::gateway::TelegramApiResult makeApiResult(bool ok, int httpCode, int errCode,
                                                          uint32_t retryAfter, const char* desc,
                                                          int32_t msgId = 0) {
    mscb::gateway::TelegramApiResult r{};
    r.ok = ok;
    r.httpCode = httpCode;
    r.errorCode = errCode;
    r.retryAfterSec = retryAfter;
    if (desc) {
        snprintf(r.description, sizeof(r.description), "%s", desc);
    }
    r.messageId = msgId;
    return r;
}

inline mscb::gateway::TelegramBotIdentity makeBotIdentity(bool ok, bool isBot,
                                                          int64_t id, const char* uname) {
    mscb::gateway::TelegramBotIdentity b{};
    b.ok = ok;
    b.isBot = isBot;
    b.botId = id;
    if (uname) {
        snprintf(b.username, sizeof(b.username), "%s", uname);
    }
    return b;
}

class MockTelegramTransport final : public mscb::gateway::ITelegramTransport {
public:
    mscb::gateway::TelegramApiResult nextGetMeRes = makeApiResult(true, 200, 0, 0, "OK", 0);
    mscb::gateway::TelegramBotIdentity nextIdentity = makeBotIdentity(true, true, 999001LL, "mscb_test_bot");
    mscb::gateway::TelegramApiResult nextGetUpdatesRes = makeApiResult(true, 200, 0, 0, "OK", 0);
    mscb::gateway::TelegramApiResult nextSendRes = makeApiResult(true, 200, 0, 0, "OK", 0);

    std::deque<mscb::gateway::TelegramUpdate> incomingQueue;
    std::vector<int64_t> observedOffsets;
    std::vector<SentTgMessage> sentMessages;
    std::vector<AnsweredCallback> answeredCallbacks;
    std::vector<std::pair<int64_t, int32_t>> deletedMessages;
    int32_t nextMessageId = 100;
    bool forceZeroMessageId = false;
    int getMeCalls = 0;
    int sendMessageCalls = 0;

    mscb::gateway::TelegramApiResult getMe(mscb::gateway::TelegramBotIdentity& outIdentity) override {
        ++getMeCalls;
        if (nextGetMeRes.ok) {
            outIdentity = nextIdentity;
        }
        return nextGetMeRes;
    }

    mscb::gateway::TelegramApiResult getUpdates(int64_t offset,
                                                mscb::gateway::TelegramUpdate* outUpdates,
                                                size_t maxUpdates,
                                                size_t& outCount) override {
        observedOffsets.push_back(offset);
        outCount = 0;
        if (!nextGetUpdatesRes.ok) {
            return nextGetUpdatesRes;
        }
        // Deliver items whose updateId >= offset (matching Telegram API contract,
        // plus allow tests to inject duplicates deliberately if needed via forceDeliverAll)
        while (!incomingQueue.empty() && outCount < maxUpdates) {
            outUpdates[outCount++] = incomingQueue.front();
            incomingQueue.pop_front();
        }
        return nextGetUpdatesRes;
    }

    mscb::gateway::TelegramApiResult sendMessage(int64_t chatId,
                                                 const char* text,
                                                 const mscb::gateway::InlineKeyboard* keyboard) override {
        ++sendMessageCalls;
        if (!nextSendRes.ok) {
            return nextSendRes;
        }
        SentTgMessage m;
        m.isEdit = false;
        m.chatId = chatId;
        m.messageId = forceZeroMessageId ? 0 : nextMessageId++;
        m.text = text ? text : "";
        if (keyboard) {
            m.hasKeyboard = true;
            m.keyboard = *keyboard;
        }
        sentMessages.push_back(m);
        mscb::gateway::TelegramApiResult r = nextSendRes;
        r.messageId = m.messageId;
        return r;
    }

    mscb::gateway::TelegramApiResult editMessageText(int64_t chatId,
                                                     int32_t messageId,
                                                     const char* text,
                                                     const mscb::gateway::InlineKeyboard* keyboard) override {
        if (!nextSendRes.ok) {
            return nextSendRes;
        }
        SentTgMessage m;
        m.isEdit = true;
        m.chatId = chatId;
        m.messageId = messageId;
        m.text = text ? text : "";
        if (keyboard) {
            m.hasKeyboard = true;
            m.keyboard = *keyboard;
        }
        sentMessages.push_back(m);
        return nextSendRes;
    }

    mscb::gateway::TelegramApiResult answerCallbackQuery(const char* callbackQueryId,
                                                         const char* text,
                                                         bool showAlert) override {
        answeredCallbacks.push_back({callbackQueryId ? callbackQueryId : "",
                                     text ? text : "",
                                     showAlert});
        return makeApiResult(true, 200, 0, 0, "OK", 0);
    }

    mscb::gateway::TelegramApiResult deleteMessage(int64_t chatId, int32_t messageId) override {
        deletedMessages.push_back({chatId, messageId});
        return makeApiResult(true, 200, 0, 0, "OK", 0);
    }
};

class MockGpioHal final : public mscb::pole::IGpioHal {
public:
    std::map<int8_t, uint8_t> levels;
    std::vector<std::pair<int8_t, uint8_t>> writeHistory;
    bool injectReadbackMismatch = false;
    uint8_t forcedMismatchLevel = 0;

    void setOutputAndLevel(int8_t pin, uint8_t level) override {
        levels[pin] = level;
        writeHistory.push_back({pin, level});
    }

    void writeLevel(int8_t pin, uint8_t level) override {
        levels[pin] = level;
        writeHistory.push_back({pin, level});
    }

    uint8_t readLevel(int8_t pin) const override {
        if (injectReadbackMismatch) {
            return forcedMismatchLevel;
        }
        auto it = levels.find(pin);
        return (it != levels.end()) ? it->second : 0xFFU;
    }
};

class MockLoraRadio final : public mscb::protocol::ILoraRadio {
public:
    bool initialized = false;
    bool failNextTx = false;
    int dropNextTxCount = 0;
    bool corruptNextTx = false;
    mscb::protocol::LoraRadioConfig lastConfig{};
    MockLoraRadio* peer = nullptr;
    std::deque<mscb::protocol::LoraRxPacket> rxQueue;
    std::vector<std::vector<uint8_t>> txLog;

    bool begin(const mscb::protocol::LoraRadioConfig& cfg) override {
        lastConfig = cfg;
        initialized = true;
        return true;
    }

    bool transmit(const uint8_t* data, size_t len) override {
        if (!initialized || failNextTx || !data || len == 0 || len > 128U) {
            return false;
        }
        std::vector<uint8_t> frame(data, data + len);
        txLog.push_back(frame);

        if (dropNextTxCount > 0) {
            --dropNextTxCount;
            return true; // Radio transmitted, RF packet lost in air
        }
        if (corruptNextTx) {
            corruptNextTx = false;
            frame[frame.size() / 2] ^= 0x5AU;
        }
        if (peer) {
            mscb::protocol::LoraRxPacket pkt{};
            memcpy(pkt.data, frame.data(), frame.size());
            pkt.len = frame.size();
            pkt.rssiDbm = -72.5f;
            pkt.snrDb = 8.5f;
            peer->rxQueue.push_back(pkt);
        }
        return true;
    }

    bool pollReceive(mscb::protocol::LoraRxPacket& outPkt) override {
        if (!initialized || rxQueue.empty()) {
            return false;
        }
        outPkt = rxQueue.front();
        rxQueue.pop_front();
        return true;
    }

    bool isInitialized() const override { return initialized; }
};

} // namespace test
} // namespace mscb
