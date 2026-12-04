#pragma once
/**
 * @file packet_codec.h
 * @brief Deterministic little-endian binary serialization/deserialization
 *        for MSCB Phase 1 headers, commands, and ACK payloads.
 */

#include "protocol_types.h"
#include <stddef.h>
#include <stdint.h>

namespace mscb {
namespace protocol {

bool encodeHeader(const PacketHeader& hdr, uint8_t* outBuf, size_t outLen);
bool decodeHeader(const uint8_t* inBuf, size_t inLen, PacketHeader& outHdr);

bool encodeCommandPayload(const CommandPayload& cmd, uint8_t* outBuf, size_t outLen);
bool decodeCommandPayload(const uint8_t* inBuf, size_t inLen, CommandPayload& outCmd);

bool encodeAckPayload(const AckPayload& ack, uint8_t* outBuf, size_t outLen);
bool decodeAckPayload(const uint8_t* inBuf, size_t inLen, AckPayload& outAck);

void buildNonce(uint16_t srcNodeId, uint32_t bootEpoch, uint32_t seqNum,
                uint8_t msgType, uint8_t outNonce[kNonceSize]);

} // namespace protocol
} // namespace mscb
