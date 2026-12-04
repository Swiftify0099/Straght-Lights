#pragma once
/**
 * @file gateway_lora_manager.h
 * @brief Non-blocking Gateway LoRa command sender, bounded retry engine,
 *        and authenticated Pole ACK verifier.
 */

#include "protocol/lora_radio.h"
#include "protocol/protocol_types.h"
#include "security/secure_channel.h"
#include "storage/gateway_storage.h"
#include <stdint.h>
#include <stdbool.h>

namespace mscb {
namespace gateway {

struct PendingLoraRequest {
    bool active = false;
    uint32_t commandId = 0;
    protocol::CommandCode cmdCode = protocol::CommandCode::kNone;
    protocol::ResponseState state = protocol::ResponseState::kStateUnknown;
    int64_t tgChatId = 0;
    int32_t tgMessageId = 0;
    uint8_t attemptsSent = 0;
    uint32_t lastTxMs = 0;
    uint32_t gatewayTimestampSec = 0;
};

struct CompletedLoraResult {
    bool valid = false;
    uint32_t commandId = 0;
    protocol::CommandCode cmdCode = protocol::CommandCode::kNone;
    protocol::ResponseState finalState = protocol::ResponseState::kStateUnknown;
    protocol::ErrorCode errorCode = protocol::ErrorCode::kNone;
    int64_t tgChatId = 0;
    int32_t tgMessageId = 0;
    bool hasAck = false;
    protocol::AckPayload ack{};
    float rssiDbm = 0.0f;
    float snrDb = 0.0f;
};

struct PoleLinkSnapshot {
    bool everCommunicated = false;
    bool online = false;
    uint32_t lastAckUptimeMs = 0;
    uint32_t lastAckEpochSec = 0;
    float lastRssiDbm = 0.0f;
    float lastSnrDb = 0.0f;
    uint32_t txCount = 0;
    uint32_t validAckCount = 0;
    uint32_t invalidAckCount = 0;
    uint32_t timeoutCount = 0;
    bool hasLastAck = false;
    protocol::AckPayload lastAck{};
};

class GatewayLoraManager {
public:
    GatewayLoraManager(uint16_t gatewayNodeId,
                       uint16_t poleNodeId,
                       protocol::ILoraRadio& radio,
                       security::SecureChannel& channel,
                       IGatewayStorage& storage);

    // Queues a command to the Pole. Returns false if busy or security channel unready.
    bool enqueueCommand(protocol::CommandCode cmd,
                        int64_t tgChatId,
                        int32_t tgMessageId,
                        uint32_t nowMs,
                        uint32_t utcEpochSec,
                        uint32_t* outCommandId = nullptr);

    // Non-blocking tick: transmits queued commands, receives ACKs, handles retries/timeouts.
    // Returns true if a command just completed (ACK verified or failed/timed out).
    bool update(uint32_t nowMs, uint32_t utcEpochSec, CompletedLoraResult& outCompleted);

    // Direct frame injection helper for tests
    bool processIncomingFrame(const uint8_t* frame, size_t frameLen,
                              float rssiDbm, float snrDb,
                              uint32_t nowMs, uint32_t utcEpochSec,
                              CompletedLoraResult& outCompleted);

    bool isBusy() const { return current_.active; }
    protocol::ResponseState currentState() const {
        return current_.active ? current_.state : protocol::ResponseState::kStateUnknown;
    }
    PoleLinkSnapshot linkSnapshot(uint32_t nowMs) const;

private:
    bool transmitAttempt(uint32_t nowMs);
    uint32_t nextCommandId();

    uint16_t gatewayNodeId_;
    uint16_t poleNodeId_;
    protocol::ILoraRadio& radio_;
    security::SecureChannel& channel_;
    IGatewayStorage& storage_;

    PendingLoraRequest current_{};
    uint16_t cmdSeqCounter_ = 0;
    PoleLinkSnapshot link_{};
};

} // namespace gateway
} // namespace mscb
