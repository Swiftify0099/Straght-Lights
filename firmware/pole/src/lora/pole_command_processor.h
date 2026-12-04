#pragma once
/**
 * @file pole_command_processor.h
 * @brief Authenticated Pole LoRa command receiver, duplicate command cache,
 *        relay actuation orchestrator, and authenticated ACK transmitter.
 */

#include "protocol/lora_radio.h"
#include "protocol/protocol_types.h"
#include "security/secure_channel.h"
#include "relay/relay_driver.h"
#include "feedback/feedback_interface.h"
#include "storage/pole_storage.h"
#include <stdint.h>

namespace mscb {
namespace pole {

struct PoleRxStats {
    uint32_t framesReceived = 0;
    uint32_t commandsAccepted = 0;
    uint32_t authFailures = 0;
    uint32_t replayRejections = 0;
    uint32_t malformedRejections = 0;
    uint32_t duplicateCommands = 0;
    uint32_t acksSent = 0;
    uint32_t ackTxFailures = 0;
    float lastRssiDbm = 0.0f;
    float lastSnrDb = 0.0f;
};

class PoleCommandProcessor {
public:
    static constexpr size_t kDuplicateCacheSize = 16;

    PoleCommandProcessor(uint16_t poleNodeId,
                         uint16_t gatewayNodeId,
                         protocol::ILoraRadio& radio,
                         security::SecureChannel& channel,
                         RelayDriver& relay,
                         const ILoadFeedbackProvider& feedback,
                         IPoleStorage& storage);

    // Polls radio and handles at most one incoming packet per call (non-blocking).
    // Returns true if a valid authenticated command was processed.
    bool pollAndProcess();

    // Direct frame entry point for deterministic unit/integration tests
    bool handleIncomingFrame(const uint8_t* frame, size_t frameLen, float rssiDbm = 0.0f, float snrDb = 0.0f);

    const PoleRxStats& stats() const { return stats_; }

private:
    struct CachedCommandAck {
        bool used = false;
        uint32_t commandId = 0;
        protocol::AckPayload ack{};
    };

    bool lookupDuplicate(uint32_t commandId, protocol::AckPayload& outAck) const;
    void recordCommandAck(uint32_t commandId, const protocol::AckPayload& ack);
    bool sendAck(protocol::AckPayload& ack);

    uint16_t poleNodeId_;
    uint16_t gatewayNodeId_;
    protocol::ILoraRadio& radio_;
    security::SecureChannel& channel_;
    RelayDriver& relay_;
    const ILoadFeedbackProvider& feedback_;
    IPoleStorage& storage_;

    CachedCommandAck dupCache_[kDuplicateCacheSize]{};
    size_t dupWriteIdx_ = 0;
    PoleRxStats stats_{};
};

} // namespace pole
} // namespace mscb
