#pragma once
/**
 * @file secure_channel.h
 * @brief Authenticated encryption (AES-256-GCM), HKDF-SHA256 key derivation,
 *        monotonic nonce tracking, and anti-replay protection for LoRa frames.
 */

#include "crypto_backend.h"
#include "key_derivation.h"
#include "replay_protection.h"
#include "protocol/protocol_types.h"
#include "protocol/packet_codec.h"
#include <stddef.h>
#include <stdint.h>

namespace mscb {
namespace security {

enum class UnprotectStatus : uint8_t {
    kOk = 0,
    kNotInitialized,
    kMalformedFrame,
    kUnknownSender,
    kWrongRecipient,
    kReplayOrStaleSeq,
    kAuthTagFailed
};

class SecureChannel {
public:
    explicit SecureChannel(const ICryptoBackend& crypto);
    ~SecureChannel();

    // Non-copyable to prevent key duplication in RAM
    SecureChannel(const SecureChannel&) = delete;
    SecureChannel& operator=(const SecureChannel&) = delete;

    // Initializes channel with master key, installation salt, local/peer IDs,
    // strictly monotonic localBootEpoch (must be >= 1 and freshly persisted to NVS),
    // and optional persisted peerMinEpoch.
    bool init(const uint8_t masterKey[32],
              const uint8_t salt[16],
              uint16_t localNodeId,
              uint16_t peerNodeId,
              uint32_t localBootEpoch,
              uint32_t peerMinEpoch = 0U);

    void wipeKeys();

    bool isReady() const { return initialized_; }
    uint32_t localBootEpoch() const { return localBootEpoch_; }
    uint32_t txSeqNum() const { return txSeqNum_; }
    uint32_t peerEpoch() const { return rxReplay_.lastEpoch(); }

    // Encrypts plaintext into wire frame: [Header(16)] [Ciphertext(ptLen)] [GCM Tag(16)].
    // Header is authenticated as AAD. Increments txSeqNum_ strictly per call.
    bool protectFrame(protocol::MsgType msgType,
                      const uint8_t* plaintext,
                      size_t ptLen,
                      uint8_t* outFrame,
                      size_t outMaxLen,
                      size_t& outFrameLen,
                      uint32_t* outSeqUsed = nullptr);

    // Authenticates and decrypts an incoming wire frame.
    // Replay window is mutated ONLY after GCM authentication succeeds.
    UnprotectStatus unprotectFrame(const uint8_t* frame,
                                   size_t frameLen,
                                   protocol::PacketHeader& outHdr,
                                   uint8_t* outPlaintext,
                                   size_t outPlaintextMax,
                                   size_t& outPlaintextLen,
                                   bool* outPeerEpochAdvanced = nullptr);

private:
    const ICryptoBackend& crypto_;
    bool initialized_ = false;
    uint16_t localNodeId_ = 0U;
    uint16_t peerNodeId_ = 0U;
    uint32_t localBootEpoch_ = 0U;
    uint32_t txSeqNum_ = 0U;
    uint8_t txKey_[32];
    uint8_t rxKey_[32];
    ReplayWindow rxReplay_;
};

} // namespace security
} // namespace mscb
