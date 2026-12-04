#include "packet_codec.h"
#include <string.h>

namespace mscb {
namespace protocol {

namespace {

inline void writeU16LE(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
}

inline void writeU32LE(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFU);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFU);
}

inline uint16_t readU16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) |
           (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

} // namespace

bool encodeHeader(const PacketHeader& hdr, uint8_t* outBuf, size_t outLen) {
    if (!outBuf || outLen < kHeaderSize) {
        return false;
    }
    outBuf[0] = hdr.magic0;
    outBuf[1] = hdr.magic1;
    outBuf[2] = hdr.version;
    outBuf[3] = static_cast<uint8_t>(hdr.msgType);
    writeU16LE(outBuf + 4, hdr.srcNodeId);
    writeU16LE(outBuf + 6, hdr.dstNodeId);
    writeU32LE(outBuf + 8, hdr.bootEpoch);
    writeU32LE(outBuf + 12, hdr.seqNum);
    return true;
}

bool decodeHeader(const uint8_t* inBuf, size_t inLen, PacketHeader& outHdr) {
    if (!inBuf || inLen < kHeaderSize) {
        return false;
    }
    if (inBuf[0] != kMagicByte0 || inBuf[1] != kMagicByte1) {
        return false;
    }
    if (inBuf[2] != kProtocolVersion) {
        return false;
    }
    uint8_t rawType = inBuf[3];
    if (rawType < static_cast<uint8_t>(MsgType::kCommand) ||
        rawType > static_cast<uint8_t>(MsgType::kPong)) {
        return false;
    }

    outHdr.magic0 = inBuf[0];
    outHdr.magic1 = inBuf[1];
    outHdr.version = inBuf[2];
    outHdr.msgType = static_cast<MsgType>(rawType);
    outHdr.srcNodeId = readU16LE(inBuf + 4);
    outHdr.dstNodeId = readU16LE(inBuf + 6);
    outHdr.bootEpoch = readU32LE(inBuf + 8);
    outHdr.seqNum = readU32LE(inBuf + 12);
    return true;
}

bool encodeCommandPayload(const CommandPayload& cmd, uint8_t* outBuf, size_t outLen) {
    if (!outBuf || outLen < kCommandPayloadSize) {
        return false;
    }
    writeU32LE(outBuf + 0, cmd.commandId);
    outBuf[4] = static_cast<uint8_t>(cmd.cmdCode);
    outBuf[5] = cmd.flags;
    writeU16LE(outBuf + 6, cmd.reserved);
    writeU32LE(outBuf + 8, cmd.gatewayTimestampSec);
    return true;
}

bool decodeCommandPayload(const uint8_t* inBuf, size_t inLen, CommandPayload& outCmd) {
    if (!inBuf || inLen != kCommandPayloadSize) {
        return false;
    }
    uint8_t rawCmd = inBuf[4];
    if (rawCmd < static_cast<uint8_t>(CommandCode::kLightOn) ||
        rawCmd > static_cast<uint8_t>(CommandCode::kCommTest)) {
        return false;
    }
    outCmd.commandId = readU32LE(inBuf + 0);
    if (outCmd.commandId == 0U) {
        return false;
    }
    outCmd.cmdCode = static_cast<CommandCode>(rawCmd);
    outCmd.flags = inBuf[5];
    outCmd.reserved = readU16LE(inBuf + 6);
    outCmd.gatewayTimestampSec = readU32LE(inBuf + 8);
    return true;
}

bool encodeAckPayload(const AckPayload& ack, uint8_t* outBuf, size_t outLen) {
    if (!outBuf || outLen < kAckPayloadSize) {
        return false;
    }
    writeU16LE(outBuf + 0, ack.poleId);
    outBuf[2] = ack.originalCmd;
    outBuf[3] = ack.authResult;
    writeU32LE(outBuf + 4, ack.commandId);
    outBuf[8] = ack.execResult;
    outBuf[9] = ack.gpioOutputState;
    outBuf[10] = ack.gpioReadbackState;
    outBuf[11] = ack.feedbackState;
    writeU16LE(outBuf + 12, ack.errorCode);
    writeU16LE(outBuf + 14, ack.statusFlags);
    writeU32LE(outBuf + 16, ack.poleBootEpoch);
    writeU32LE(outBuf + 20, ack.poleSeqNum);
    return true;
}

bool decodeAckPayload(const uint8_t* inBuf, size_t inLen, AckPayload& outAck) {
    if (!inBuf || inLen != kAckPayloadSize) {
        return false;
    }
    outAck.poleId = readU16LE(inBuf + 0);
    outAck.originalCmd = inBuf[2];
    outAck.authResult = inBuf[3];
    outAck.commandId = readU32LE(inBuf + 4);
    outAck.execResult = inBuf[8];
    outAck.gpioOutputState = inBuf[9];
    outAck.gpioReadbackState = inBuf[10];
    outAck.feedbackState = inBuf[11];
    outAck.errorCode = readU16LE(inBuf + 12);
    outAck.statusFlags = readU16LE(inBuf + 14);
    outAck.poleBootEpoch = readU32LE(inBuf + 16);
    outAck.poleSeqNum = readU32LE(inBuf + 20);
    return true;
}

void buildNonce(uint16_t srcNodeId, uint32_t bootEpoch, uint32_t seqNum,
                uint8_t msgType, uint8_t outNonce[kNonceSize]) {
    writeU16LE(outNonce + 0, srcNodeId);
    writeU32LE(outNonce + 2, bootEpoch);
    writeU32LE(outNonce + 6, seqNum);
    outNonce[10] = msgType;
    outNonce[11] = 0x01U; // Phase 1 domain separator
}

} // namespace protocol
} // namespace mscb
