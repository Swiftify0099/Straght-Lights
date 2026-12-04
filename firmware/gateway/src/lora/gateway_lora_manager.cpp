#include "gateway_lora_manager.h"
#include "config/build_config.h"
#include "protocol/packet_codec.h"

namespace mscb {
namespace gateway {

GatewayLoraManager::GatewayLoraManager(uint16_t gatewayNodeId,
                                       uint16_t poleNodeId,
                                       protocol::ILoraRadio& radio,
                                       security::SecureChannel& channel,
                                       IGatewayStorage& storage)
    : gatewayNodeId_(gatewayNodeId),
      poleNodeId_(poleNodeId),
      radio_(radio),
      channel_(channel),
      storage_(storage) {}

uint32_t GatewayLoraManager::nextCommandId() {
    ++cmdSeqCounter_;
    if (cmdSeqCounter_ == 0U) {
        cmdSeqCounter_ = 1U;
    }
    const uint32_t epochPart = (channel_.localBootEpoch() & 0xFFFFU) << 16;
    uint32_t id = epochPart | static_cast<uint32_t>(cmdSeqCounter_);
    if (id == 0U) {
        id = 1U;
    }
    return id;
}

bool GatewayLoraManager::enqueueCommand(protocol::CommandCode cmd,
                                        int64_t tgChatId,
                                        int32_t tgMessageId,
                                        uint32_t nowMs,
                                        uint32_t utcEpochSec,
                                        uint32_t* outCommandId) {
    if (current_.active || !channel_.isReady() || !radio_.isInitialized()) {
        return false;
    }
    if (cmd < protocol::CommandCode::kLightOn || cmd > protocol::CommandCode::kCommTest) {
        return false;
    }

    current_ = PendingLoraRequest{};
    current_.active = true;
    current_.commandId = nextCommandId();
    current_.cmdCode = cmd;
    current_.state = protocol::ResponseState::kCommandQueued;
    current_.tgChatId = tgChatId;
    current_.tgMessageId = tgMessageId;
    current_.attemptsSent = 0;
    current_.lastTxMs = nowMs;
    current_.gatewayTimestampSec = utcEpochSec;

    if (outCommandId) {
        *outCommandId = current_.commandId;
    }
    return true;
}

bool GatewayLoraManager::transmitAttempt(uint32_t nowMs) {
    protocol::CommandPayload payload{};
    payload.commandId = current_.commandId;
    payload.cmdCode = current_.cmdCode;
    payload.flags = 0U;
    payload.reserved = 0U;
    payload.gatewayTimestampSec = current_.gatewayTimestampSec;

    uint8_t pt[protocol::kCommandPayloadSize];
    if (!protocol::encodeCommandPayload(payload, pt, sizeof(pt))) {
        return false;
    }

    uint8_t frame[protocol::kMaxFrameSize];
    size_t frameLen = 0;
    if (!channel_.protectFrame(protocol::MsgType::kCommand, pt, sizeof(pt),
                               frame, sizeof(frame), frameLen)) {
        return false;
    }

    if (!radio_.transmit(frame, frameLen)) {
        return false;
    }

    ++current_.attemptsSent;
    current_.lastTxMs = nowMs;
    current_.state = protocol::ResponseState::kLoraTransmitted;
    ++link_.txCount;
    return true;
}

bool GatewayLoraManager::processIncomingFrame(const uint8_t* frame, size_t frameLen,
                                              float rssiDbm, float snrDb,
                                              uint32_t nowMs, uint32_t utcEpochSec,
                                              CompletedLoraResult& outCompleted) {
    outCompleted = CompletedLoraResult{};

    protocol::PacketHeader hdr{};
    uint8_t pt[protocol::kMaxPlaintextSize];
    size_t ptLen = 0;
    bool peerEpochAdvanced = false;

    const security::UnprotectStatus st = channel_.unprotectFrame(
        frame, frameLen, hdr, pt, sizeof(pt), ptLen, &peerEpochAdvanced);

    if (st != security::UnprotectStatus::kOk) {
        ++link_.invalidAckCount;
        return false;
    }

    if (peerEpochAdvanced) {
        storage_.setPeerMinEpoch(poleNodeId_, hdr.bootEpoch);
    }

    if (hdr.msgType != protocol::MsgType::kAck) {
        ++link_.invalidAckCount;
        return false;
    }

    protocol::AckPayload ack{};
    if (!protocol::decodeAckPayload(pt, ptLen, ack)) {
        ++link_.invalidAckCount;
        return false;
    }

    // Verify Pole ID matches expected source
    if (ack.poleId != poleNodeId_ || hdr.srcNodeId != poleNodeId_) {
        ++link_.invalidAckCount;
        return false;
    }

    // Check against active pending command
    if (!current_.active ||
        ack.commandId != current_.commandId ||
        ack.originalCmd != static_cast<uint8_t>(current_.cmdCode)) {
        ++link_.invalidAckCount;
        return false;
    }

    // Authenticated valid ACK for the active command!
    ++link_.validAckCount;
    link_.everCommunicated = true;
    link_.online = true;
    link_.lastAckUptimeMs = nowMs;
    link_.lastAckEpochSec = utcEpochSec;
    link_.lastRssiDbm = rssiDbm;
    link_.lastSnrDb = snrDb;
    link_.hasLastAck = true;
    link_.lastAck = ack;

    outCompleted.valid = true;
    outCompleted.commandId = current_.commandId;
    outCompleted.cmdCode = current_.cmdCode;
    outCompleted.tgChatId = current_.tgChatId;
    outCompleted.tgMessageId = current_.tgMessageId;
    outCompleted.hasAck = true;
    outCompleted.ack = ack;
    outCompleted.rssiDbm = rssiDbm;
    outCompleted.snrDb = snrDb;
    outCompleted.errorCode = static_cast<protocol::ErrorCode>(ack.errorCode);

    const protocol::LightState ls = protocol::deriveLightState(ack);
    const bool execBlockedOrError =
        (ack.execResult == static_cast<uint8_t>(protocol::ExecResult::kBlockedBySafetyLock)) ||
        (ack.execResult == static_cast<uint8_t>(protocol::ExecResult::kInvalidCommand)) ||
        (ack.execResult == static_cast<uint8_t>(protocol::ExecResult::kHardwareError));

    if (execBlockedOrError) {
        outCompleted.finalState = protocol::ResponseState::kCommandFailed;
    } else if (ls == protocol::LightState::kConfirmedOn ||
               ls == protocol::LightState::kConfirmedOff) {
        outCompleted.finalState = protocol::ResponseState::kLoadConfirmed;
    } else if ((ack.statusFlags & protocol::status_flags::kGpioOutputApplied) != 0U) {
        outCompleted.finalState = protocol::ResponseState::kGpioOutputApplied;
    } else {
        outCompleted.finalState = protocol::ResponseState::kPoleAckReceived;
    }

    current_.active = false;
    return true;
}

bool GatewayLoraManager::update(uint32_t nowMs, uint32_t utcEpochSec,
                                CompletedLoraResult& outCompleted) {
    outCompleted = CompletedLoraResult{};

    // Poll radio for incoming frames regardless of active command
    protocol::LoraRxPacket pkt{};
    if (radio_.pollReceive(pkt)) {
        if (processIncomingFrame(pkt.data, pkt.len, pkt.rssiDbm, pkt.snrDb,
                                 nowMs, utcEpochSec, outCompleted)) {
            return true;
        }
    }

    if (!current_.active) {
        // Refresh online timeout status
        if (link_.online &&
            static_cast<uint32_t>(nowMs - link_.lastAckUptimeMs) >= MSCB_LORA_POLE_OFFLINE_MS) {
            link_.online = false;
        }
        return false;
    }

    // Initial transmission
    if (current_.attemptsSent == 0U) {
        if (!transmitAttempt(nowMs)) {
            outCompleted.valid = true;
            outCompleted.commandId = current_.commandId;
            outCompleted.cmdCode = current_.cmdCode;
            outCompleted.finalState = protocol::ResponseState::kCommandFailed;
            outCompleted.errorCode = protocol::ErrorCode::kRadioTxFailed;
            outCompleted.tgChatId = current_.tgChatId;
            outCompleted.tgMessageId = current_.tgMessageId;
            outCompleted.hasAck = false;
            current_.active = false;
            return true;
        }
        return false;
    }

    // Check ACK timeout for current attempt
    if (static_cast<uint32_t>(nowMs - current_.lastTxMs) >= MSCB_LORA_ACK_TIMEOUT_MS) {
        const uint8_t maxAttempts = static_cast<uint8_t>(1U + MSCB_LORA_MAX_RETRIES);
        if (current_.attemptsSent < maxAttempts) {
            if (!transmitAttempt(nowMs)) {
                outCompleted.valid = true;
                outCompleted.commandId = current_.commandId;
                outCompleted.cmdCode = current_.cmdCode;
                outCompleted.finalState = protocol::ResponseState::kCommandFailed;
                outCompleted.errorCode = protocol::ErrorCode::kRadioTxFailed;
                outCompleted.tgChatId = current_.tgChatId;
                outCompleted.tgMessageId = current_.tgMessageId;
                outCompleted.hasAck = false;
                current_.active = false;
                return true;
            }
            return false;
        }

        // Exhausted retries -> ACK_TIMEOUT
        ++link_.timeoutCount;
        link_.online = false;

        outCompleted.valid = true;
        outCompleted.commandId = current_.commandId;
        outCompleted.cmdCode = current_.cmdCode;
        outCompleted.finalState = protocol::ResponseState::kAckTimeout;
        outCompleted.errorCode = protocol::ErrorCode::kAckTimeout;
        outCompleted.tgChatId = current_.tgChatId;
        outCompleted.tgMessageId = current_.tgMessageId;
        outCompleted.hasAck = false;
        current_.active = false;
        return true;
    }

    return false;
}

PoleLinkSnapshot GatewayLoraManager::linkSnapshot(uint32_t nowMs) const {
    PoleLinkSnapshot snap = link_;
    if (snap.online &&
        static_cast<uint32_t>(nowMs - snap.lastAckUptimeMs) >= MSCB_LORA_POLE_OFFLINE_MS) {
        snap.online = false;
    }
    return snap;
}

} // namespace gateway
} // namespace mscb
