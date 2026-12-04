#include "pole_command_processor.h"
#include "protocol/packet_codec.h"
#include <string.h>

namespace mscb {
namespace pole {

PoleCommandProcessor::PoleCommandProcessor(uint16_t poleNodeId,
                                           uint16_t gatewayNodeId,
                                           protocol::ILoraRadio& radio,
                                           security::SecureChannel& channel,
                                           RelayDriver& relay,
                                           const ILoadFeedbackProvider& feedback,
                                           IPoleStorage& storage)
    : poleNodeId_(poleNodeId),
      gatewayNodeId_(gatewayNodeId),
      radio_(radio),
      channel_(channel),
      relay_(relay),
      feedback_(feedback),
      storage_(storage) {}

bool PoleCommandProcessor::pollAndProcess() {
    protocol::LoraRxPacket pkt{};
    if (!radio_.pollReceive(pkt)) {
        return false;
    }
    return handleIncomingFrame(pkt.data, pkt.len, pkt.rssiDbm, pkt.snrDb);
}

bool PoleCommandProcessor::lookupDuplicate(uint32_t commandId, protocol::AckPayload& outAck) const {
    for (size_t i = 0; i < kDuplicateCacheSize; ++i) {
        if (dupCache_[i].used && dupCache_[i].commandId == commandId) {
            outAck = dupCache_[i].ack;
            return true;
        }
    }
    return false;
}

void PoleCommandProcessor::recordCommandAck(uint32_t commandId, const protocol::AckPayload& ack) {
    dupCache_[dupWriteIdx_].used = true;
    dupCache_[dupWriteIdx_].commandId = commandId;
    dupCache_[dupWriteIdx_].ack = ack;
    dupWriteIdx_ = (dupWriteIdx_ + 1U) % kDuplicateCacheSize;
}

bool PoleCommandProcessor::sendAck(protocol::AckPayload& ack) {
    // Sequence number used for this ACK transmission is assigned by SecureChannel
    ack.poleBootEpoch = channel_.localBootEpoch();
    ack.poleSeqNum = channel_.txSeqNum() + 1U;

    uint8_t ptBuf[protocol::kAckPayloadSize];
    if (!protocol::encodeAckPayload(ack, ptBuf, sizeof(ptBuf))) {
        ++stats_.ackTxFailures;
        return false;
    }

    uint8_t frameBuf[protocol::kMaxFrameSize];
    size_t frameLen = 0;
    uint32_t actualSeq = 0;
    if (!channel_.protectFrame(protocol::MsgType::kAck, ptBuf, sizeof(ptBuf),
                               frameBuf, sizeof(frameBuf), frameLen, &actualSeq)) {
        ++stats_.ackTxFailures;
        return false;
    }

    if (!radio_.transmit(frameBuf, frameLen)) {
        ++stats_.ackTxFailures;
        return false;
    }
    ++stats_.acksSent;
    return true;
}

bool PoleCommandProcessor::handleIncomingFrame(const uint8_t* frame, size_t frameLen,
                                               float rssiDbm, float snrDb) {
    ++stats_.framesReceived;
    stats_.lastRssiDbm = rssiDbm;
    stats_.lastSnrDb = snrDb;

    protocol::PacketHeader hdr{};
    uint8_t pt[protocol::kMaxPlaintextSize];
    size_t ptLen = 0;
    bool peerEpochAdvanced = false;

    const security::UnprotectStatus st = channel_.unprotectFrame(
        frame, frameLen, hdr, pt, sizeof(pt), ptLen, &peerEpochAdvanced);

    if (st != security::UnprotectStatus::kOk) {
        // NEVER actuate relay on any unauthenticated/invalid/replayed frame
        if (st == security::UnprotectStatus::kAuthTagFailed) {
            ++stats_.authFailures;
        } else if (st == security::UnprotectStatus::kReplayOrStaleSeq) {
            ++stats_.replayRejections;
        } else {
            ++stats_.malformedRejections;
        }
        return false;
    }

    if (peerEpochAdvanced) {
        storage_.setPeerMinEpoch(gatewayNodeId_, hdr.bootEpoch);
    }

    if (hdr.msgType != protocol::MsgType::kCommand) {
        ++stats_.malformedRejections;
        return false;
    }

    protocol::CommandPayload cmd{};
    if (!protocol::decodeCommandPayload(pt, ptLen, cmd)) {
        ++stats_.malformedRejections;
        return false;
    }

    ++stats_.commandsAccepted;

    // Duplicate command check: NEVER re-operate or toggle relay
    protocol::AckPayload cachedAck{};
    if (lookupDuplicate(cmd.commandId, cachedAck)) {
        ++stats_.duplicateCommands;
        cachedAck.execResult = static_cast<uint8_t>(protocol::ExecResult::kDuplicateCached);
        cachedAck.statusFlags |= protocol::status_flags::kDuplicateCommand;
        sendAck(cachedAck);
        return true;
    }

    RelayActionOutcome relayOut{};
    switch (cmd.cmdCode) {
        case protocol::CommandCode::kLightOn:
            relayOut = relay_.turnOn();
            break;
        case protocol::CommandCode::kLightOff:
            relayOut = relay_.turnOff();
            break;
        case protocol::CommandCode::kStatusQuery:
        case protocol::CommandCode::kCommTest:
            relayOut = relay_.queryState();
            break;
        default:
            relayOut = relay_.queryState();
            relayOut.execResult = protocol::ExecResult::kInvalidCommand;
            relayOut.errorCode = protocol::ErrorCode::kInvalidCommand;
            break;
    }

    const FeedbackSnapshot fb = feedback_.sample();

    protocol::AckPayload ack{};
    ack.poleId = poleNodeId_;
    ack.originalCmd = static_cast<uint8_t>(cmd.cmdCode);
    ack.authResult = static_cast<uint8_t>(protocol::AuthResult::kAuthOk);
    ack.commandId = cmd.commandId;
    ack.execResult = static_cast<uint8_t>(relayOut.execResult);
    ack.gpioOutputState = static_cast<uint8_t>(relayOut.outputState);
    ack.gpioReadbackState = static_cast<uint8_t>(relayOut.readbackState);
    ack.feedbackState = static_cast<uint8_t>(fb.feedbackState);
    ack.errorCode = static_cast<uint16_t>(relayOut.errorCode);

    uint16_t flags = protocol::status_flags::kCommandReceived |
                     protocol::status_flags::kCommandAuthenticated;
    if (relayOut.outputApplied) {
        flags |= protocol::status_flags::kGpioOutputApplied;
    }
    if (relayOut.safetyLocked) {
        flags |= protocol::status_flags::kSafetyLockActive;
    }
    if (fb.relayContactConfirmed) {
        flags |= protocol::status_flags::kRelayContactConfirmed;
    }
    if (fb.loadCurrentConfirmed) {
        flags |= protocol::status_flags::kLoadCurrentConfirmed;
    }
    ack.statusFlags = flags;

    recordCommandAck(cmd.commandId, ack);
    sendAck(ack);
    return true;
}

} // namespace pole
} // namespace mscb
