#include "../native/test_harness.h"
#include "protocol/protocol_types.h"
#include "protocol/packet_codec.h"
#include "config/board_pins.h"
#include <string.h>

using namespace mscb::protocol;

MSCB_TEST(Protocol, HeaderRoundtripAndRejections) {
    PacketHeader hdr{};
    hdr.magic0 = kMagicByte0;
    hdr.magic1 = kMagicByte1;
    hdr.version = kProtocolVersion;
    hdr.msgType = MsgType::kCommand;
    hdr.srcNodeId = 0x0001U;
    hdr.dstNodeId = 0x0002U;
    hdr.bootEpoch = 42UL;
    hdr.seqNum = 1337UL;

    uint8_t buf[kHeaderSize]{};
    EXPECT_TRUE(encodeHeader(hdr, buf, sizeof(buf)));

    PacketHeader decoded{};
    EXPECT_TRUE(decodeHeader(buf, sizeof(buf), decoded));
    EXPECT_EQ(decoded.magic0, kMagicByte0);
    EXPECT_EQ(decoded.magic1, kMagicByte1);
    EXPECT_EQ(decoded.version, kProtocolVersion);
    EXPECT_TRUE(decoded.msgType == MsgType::kCommand);
    EXPECT_EQ(decoded.srcNodeId, 0x0001U);
    EXPECT_EQ(decoded.dstNodeId, 0x0002U);
    EXPECT_EQ(decoded.bootEpoch, 42UL);
    EXPECT_EQ(decoded.seqNum, 1337UL);

    // Reject corrupted magic
    uint8_t bad[kHeaderSize];
    memcpy(bad, buf, sizeof(buf));
    bad[0] = 'X';
    EXPECT_FALSE(decodeHeader(bad, sizeof(bad), decoded));

    // Reject wrong version
    memcpy(bad, buf, sizeof(buf));
    bad[2] = 99U;
    EXPECT_FALSE(decodeHeader(bad, sizeof(bad), decoded));

    // Reject invalid msgType
    memcpy(bad, buf, sizeof(buf));
    bad[3] = 0x7FU;
    EXPECT_FALSE(decodeHeader(bad, sizeof(bad), decoded));

    // Reject short buffer
    EXPECT_FALSE(decodeHeader(buf, kHeaderSize - 1, decoded));
}

MSCB_TEST(Protocol, CommandPayloadRoundtripAndValidation) {
    CommandPayload cmd{};
    cmd.commandId = 0x00010007UL;
    cmd.cmdCode = CommandCode::kLightOn;
    cmd.flags = 0;
    cmd.reserved = 0;
    cmd.gatewayTimestampSec = 1765000000UL;

    uint8_t buf[kCommandPayloadSize]{};
    EXPECT_TRUE(encodeCommandPayload(cmd, buf, sizeof(buf)));

    CommandPayload decoded{};
    EXPECT_TRUE(decodeCommandPayload(buf, sizeof(buf), decoded));
    EXPECT_EQ(decoded.commandId, cmd.commandId);
    EXPECT_TRUE(decoded.cmdCode == CommandCode::kLightOn);
    EXPECT_EQ(decoded.gatewayTimestampSec, cmd.gatewayTimestampSec);

    // Reject commandId == 0
    cmd.commandId = 0U;
    EXPECT_TRUE(encodeCommandPayload(cmd, buf, sizeof(buf)));
    EXPECT_FALSE(decodeCommandPayload(buf, sizeof(buf), decoded));

    // Reject invalid command code
    cmd.commandId = 5U;
    cmd.cmdCode = static_cast<CommandCode>(0x99U);
    EXPECT_TRUE(encodeCommandPayload(cmd, buf, sizeof(buf)));
    EXPECT_FALSE(decodeCommandPayload(buf, sizeof(buf), decoded));
}

MSCB_TEST(Protocol, AckPayloadAndTruthfulLightStateDerivation) {
    AckPayload ack{};
    ack.poleId = 0x0002U;
    ack.originalCmd = static_cast<uint8_t>(CommandCode::kLightOn);
    ack.authResult = static_cast<uint8_t>(AuthResult::kAuthOk);
    ack.commandId = 99U;
    ack.execResult = static_cast<uint8_t>(ExecResult::kSuccess);
    ack.gpioOutputState = static_cast<uint8_t>(GpioOutputState::kOnLow);
    ack.gpioReadbackState = static_cast<uint8_t>(GpioReadbackState::kLowOn);
    ack.feedbackState = static_cast<uint8_t>(FeedbackState::kNotConfigured);
    ack.errorCode = static_cast<uint16_t>(ErrorCode::kNone);
    ack.statusFlags = status_flags::kCommandReceived |
                      status_flags::kCommandAuthenticated |
                      status_flags::kGpioOutputApplied;
    ack.poleBootEpoch = 3U;
    ack.poleSeqNum = 12U;

    uint8_t buf[kAckPayloadSize]{};
    EXPECT_TRUE(encodeAckPayload(ack, buf, sizeof(buf)));

    AckPayload decoded{};
    EXPECT_TRUE(decodeAckPayload(buf, sizeof(buf), decoded));
    EXPECT_EQ(decoded.poleId, 0x0002U);
    EXPECT_EQ(decoded.commandId, 99U);
    EXPECT_EQ(decoded.poleBootEpoch, 3U);
    EXPECT_EQ(decoded.poleSeqNum, 12U);

    // Without physical contact & load feedback flags, light state MUST NOT claim kConfirmedOn!
    EXPECT_TRUE(deriveLightState(decoded) == LightState::kOutputOnUnverified);

    // Only when physical contact AND load current are confirmed can it report kConfirmedOn
    decoded.statusFlags |= status_flags::kRelayContactConfirmed | status_flags::kLoadCurrentConfirmed;
    decoded.feedbackState = static_cast<uint8_t>(FeedbackState::kConfirmedOn);
    EXPECT_TRUE(deriveLightState(decoded) == LightState::kConfirmedOn);
}

MSCB_TEST(Protocol, PinMappingsAndPhase1LoRaDefaultsVerified) {
    EXPECT_EQ(mscb::pins::PolePins::relay, 26);
    EXPECT_TRUE(mscb::pins::PolePins::relayActiveLow);
    EXPECT_EQ(mscb::pins::PolePins::relayOnLevel, 0);
    EXPECT_EQ(mscb::pins::PolePins::relayOffLevel, 1);
    EXPECT_EQ(mscb::pins::PolePins::feedbackSensorPin, -1);
    EXPECT_EQ(MSCB_LORA_SPREADING_FACTOR, 11U);
    EXPECT_EQ(MSCB_LORA_BANDWIDTH_HZ, 125000UL);
    EXPECT_EQ(MSCB_LORA_CODING_RATE, 5U);
    EXPECT_EQ(MSCB_LORA_PREAMBLE_LEN, 8U);
    EXPECT_TRUE(MSCB_LORA_CRC_ENABLED);
    EXPECT_EQ(MSCB_RELAYS_LOCKED_DISABLED, 1);
}
