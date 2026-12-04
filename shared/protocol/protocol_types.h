#pragma once
/**
 * @file protocol_types.h
 * @brief Authoritative Phase 1 LoRa wire protocol, command, ACK, and state types.
 *
 * Single source of truth shared by Gateway, Pole, and automated test suite.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "config/build_config.h"

namespace mscb {
namespace protocol {

static constexpr uint8_t kMagicByte0 = 'M';
static constexpr uint8_t kMagicByte1 = 'P';
static constexpr uint8_t kProtocolVersion = MSCB_PROTOCOL_VERSION;

static constexpr size_t kHeaderSize = 16;
static constexpr size_t kNonceSize = 12;
static constexpr size_t kGcmTagSize = 16;
static constexpr size_t kCommandPayloadSize = 12;
static constexpr size_t kAckPayloadSize = 24;
static constexpr size_t kMaxPlaintextSize = 64;
static constexpr size_t kMaxFrameSize = kHeaderSize + kMaxPlaintextSize + kGcmTagSize;

enum class MsgType : uint8_t {
    kInvalid     = 0x00,
    kCommand     = 0x01,
    kAck         = 0x02,
    kPing        = 0x03,
    kPong        = 0x04
};

enum class CommandCode : uint8_t {
    kNone        = 0x00,
    kLightOn     = 0x01,
    kLightOff    = 0x02,
    kStatusQuery = 0x03,
    kCommTest    = 0x04
};

enum class AuthResult : uint8_t {
    kUnknown     = 0x00,
    kAuthOk      = 0x01,
    kAuthFailed  = 0x02,
    kReplay      = 0x03,
    kUnknownNode = 0x04
};

enum class ExecResult : uint8_t {
    kNone                  = 0x00,
    kSuccess               = 0x01,
    kIdempotentNoop        = 0x02,
    kDuplicateCached       = 0x03,
    kBlockedBySafetyLock   = 0x04,
    kInvalidCommand        = 0x05,
    kHardwareError         = 0x06
};

enum class GpioOutputState : uint8_t {
    kUnknown = 0x00,
    kOffHigh = 0x01,  // Active LOW relay OFF => GPIO26 = HIGH
    kOnLow   = 0x02   // Active LOW relay ON  => GPIO26 = LOW
};

enum class GpioReadbackState : uint8_t {
    kUnverified = 0x00,
    kHighOff    = 0x01,
    kLowOn      = 0x02,
    kMismatch   = 0x03
};

enum class FeedbackState : uint8_t {
    kNotConfigured = 0x00,
    kConfirmedOn   = 0x01,
    kConfirmedOff  = 0x02,
    kFault         = 0x03
};

enum class LightState : uint8_t {
    kUnknown             = 0x00,
    kOutputOnUnverified  = 0x01,
    kOutputOffUnverified = 0x02,
    kConfirmedOn         = 0x03,
    kConfirmedOff        = 0x04
};

enum class ErrorCode : uint16_t {
    kNone                = 0x0000,
    kSafetyLocked        = 0x0001,
    kInvalidCommand      = 0x0002,
    kUnknownTarget       = 0x0003,
    kDuplicateCommand    = 0x0004,
    kGpioReadbackMismatch= 0x0005,
    kAuthFailure         = 0x0006,
    kReplayRejected      = 0x0007,
    kAckTimeout          = 0x0008,
    kRadioTxFailed       = 0x0009,
    kNonceExhausted      = 0x000A,
    kNvsFailure          = 0x000B
};

// Explicit Telegram / Gateway response states required by Section 10
enum class ResponseState : uint8_t {
    kRequestReceived    = 0,
    kRequestAuthorized  = 1,
    kCommandQueued      = 2,
    kLoraTransmitted    = 3,
    kPoleAckReceived    = 4,
    kGpioOutputApplied  = 5,
    kLoadConfirmed      = 6,
    kCommandFailed      = 7,
    kAckTimeout         = 8,
    kStateUnknown       = 9
};

// Separate status bitflags inside ACK
namespace status_flags {
    static constexpr uint16_t kCommandReceived      = (1U << 0);
    static constexpr uint16_t kCommandAuthenticated = (1U << 1);
    static constexpr uint16_t kGpioOutputApplied    = (1U << 2);
    static constexpr uint16_t kRelayContactConfirmed= (1U << 3);
    static constexpr uint16_t kLoadCurrentConfirmed = (1U << 4);
    static constexpr uint16_t kSafetyLockActive     = (1U << 5);
    static constexpr uint16_t kDuplicateCommand     = (1U << 6);
} // namespace status_flags

struct PacketHeader {
    uint8_t  magic0;
    uint8_t  magic1;
    uint8_t  version;
    MsgType  msgType;
    uint16_t srcNodeId;
    uint16_t dstNodeId;
    uint32_t bootEpoch;
    uint32_t seqNum;
};

struct CommandPayload {
    uint32_t    commandId;
    CommandCode cmdCode;
    uint8_t     flags;
    uint16_t    reserved;
    uint32_t    gatewayTimestampSec;
};

struct AckPayload {
    uint16_t          poleId;
    uint8_t           originalCmd;       // CommandCode
    uint8_t           authResult;        // AuthResult
    uint32_t          commandId;
    uint8_t           execResult;        // ExecResult
    uint8_t           gpioOutputState;   // GpioOutputState
    uint8_t           gpioReadbackState; // GpioReadbackState
    uint8_t           feedbackState;     // FeedbackState
    uint16_t          errorCode;         // ErrorCode
    uint16_t          statusFlags;       // status_flags bitmask
    uint32_t          poleBootEpoch;
    uint32_t          poleSeqNum;
    // Derived in-memory helper field (lightState encoded in upper/dedicated bits or derived consistently)
};

// Helper to derive truthful LightState from AckPayload without ever overclaiming.
inline LightState deriveLightState(const AckPayload& ack) {
    const bool loadConfirmed = (ack.statusFlags & status_flags::kLoadCurrentConfirmed) != 0;
    const bool contactConfirmed = (ack.statusFlags & status_flags::kRelayContactConfirmed) != 0;
    const bool gpioApplied = (ack.statusFlags & status_flags::kGpioOutputApplied) != 0;

    if (loadConfirmed && contactConfirmed) {
        if (ack.feedbackState == static_cast<uint8_t>(FeedbackState::kConfirmedOn)) {
            return LightState::kConfirmedOn;
        }
        if (ack.feedbackState == static_cast<uint8_t>(FeedbackState::kConfirmedOff)) {
            return LightState::kConfirmedOff;
        }
    }
    if (gpioApplied) {
        if (ack.gpioOutputState == static_cast<uint8_t>(GpioOutputState::kOnLow)) {
            return LightState::kOutputOnUnverified;
        }
        if (ack.gpioOutputState == static_cast<uint8_t>(GpioOutputState::kOffHigh)) {
            return LightState::kOutputOffUnverified;
        }
    }
    return LightState::kUnknown;
}

inline const char* commandCodeToStr(CommandCode cmd) {
    switch (cmd) {
        case CommandCode::kLightOn:     return "LIGHT ON";
        case CommandCode::kLightOff:    return "LIGHT OFF";
        case CommandCode::kStatusQuery: return "STATUS QUERY";
        case CommandCode::kCommTest:    return "COMM TEST";
        default:                        return "NONE";
    }
}

inline const char* responseStateToStr(ResponseState s) {
    switch (s) {
        case ResponseState::kRequestReceived:   return "REQUEST_RECEIVED";
        case ResponseState::kRequestAuthorized: return "REQUEST_AUTHORIZED";
        case ResponseState::kCommandQueued:     return "COMMAND_QUEUED";
        case ResponseState::kLoraTransmitted:   return "LORA_TRANSMITTED";
        case ResponseState::kPoleAckReceived:   return "POLE_ACK_RECEIVED";
        case ResponseState::kGpioOutputApplied: return "GPIO_OUTPUT_APPLIED";
        case ResponseState::kLoadConfirmed:     return "LOAD_CONFIRMED";
        case ResponseState::kCommandFailed:     return "COMMAND_FAILED";
        case ResponseState::kAckTimeout:        return "ACK_TIMEOUT";
        default:                                return "STATE_UNKNOWN";
    }
}

inline const char* gpioOutputStateToStr(GpioOutputState g) {
    switch (g) {
        case GpioOutputState::kOffHigh: return "GPIO26 HIGH (OFF)";
        case GpioOutputState::kOnLow:   return "GPIO26 LOW (ON)";
        default:                        return "UNKNOWN";
    }
}

inline const char* feedbackStateToStr(FeedbackState f) {
    switch (f) {
        case FeedbackState::kNotConfigured: return "NOT CONFIGURED";
        case FeedbackState::kConfirmedOn:   return "CONFIRMED ON";
        case FeedbackState::kConfirmedOff:  return "CONFIRMED OFF";
        case FeedbackState::kFault:         return "FAULT";
        default:                            return "UNKNOWN";
    }
}

inline const char* errorCodeToStr(ErrorCode e) {
    switch (e) {
        case ErrorCode::kNone:                 return "NONE";
        case ErrorCode::kSafetyLocked:         return "MSCB_RELAYS_LOCKED_DISABLED";
        case ErrorCode::kInvalidCommand:       return "INVALID_COMMAND";
        case ErrorCode::kUnknownTarget:        return "UNKNOWN_TARGET";
        case ErrorCode::kDuplicateCommand:     return "DUPLICATE_COMMAND";
        case ErrorCode::kGpioReadbackMismatch: return "GPIO_READBACK_MISMATCH";
        case ErrorCode::kAuthFailure:          return "AUTH_FAILURE";
        case ErrorCode::kReplayRejected:       return "REPLAY_REJECTED";
        case ErrorCode::kAckTimeout:           return "ACK_TIMEOUT";
        case ErrorCode::kRadioTxFailed:        return "RADIO_TX_FAILED";
        case ErrorCode::kNonceExhausted:       return "NONCE_EXHAUSTED";
        case ErrorCode::kNvsFailure:           return "NVS_FAILURE";
        default:                               return "UNKNOWN_ERROR";
    }
}

} // namespace protocol
} // namespace mscb
