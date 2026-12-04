#include "secure_channel.h"
#include <string.h>

namespace mscb {
namespace security {

SecureChannel::SecureChannel(const ICryptoBackend& crypto)
    : crypto_(crypto) {
    memset(txKey_, 0, sizeof(txKey_));
    memset(rxKey_, 0, sizeof(rxKey_));
}

SecureChannel::~SecureChannel() {
    wipeKeys();
}

void SecureChannel::wipeKeys() {
    secureZero(txKey_, sizeof(txKey_));
    secureZero(rxKey_, sizeof(rxKey_));
    initialized_ = false;
    localBootEpoch_ = 0U;
    txSeqNum_ = 0U;
}

bool SecureChannel::init(const uint8_t masterKey[32],
                         const uint8_t salt[16],
                         uint16_t localNodeId,
                         uint16_t peerNodeId,
                         uint32_t localBootEpoch,
                         uint32_t peerMinEpoch) {
    wipeKeys();
    if (!masterKey || !salt || localBootEpoch == 0U ||
        localNodeId == 0U || peerNodeId == 0U || localNodeId == peerNodeId) {
        return false;
    }

    if (!deriveDirectionalKey(crypto_, masterKey, salt, localNodeId, peerNodeId, txKey_)) {
        wipeKeys();
        return false;
    }
    if (!deriveDirectionalKey(crypto_, masterKey, salt, peerNodeId, localNodeId, rxKey_)) {
        wipeKeys();
        return false;
    }

    localNodeId_ = localNodeId;
    peerNodeId_ = peerNodeId;
    localBootEpoch_ = localBootEpoch;
    txSeqNum_ = 0U;
    rxReplay_.reset(peerMinEpoch);
    initialized_ = true;
    return true;
}

bool SecureChannel::protectFrame(protocol::MsgType msgType,
                                 const uint8_t* plaintext,
                                 size_t ptLen,
                                 uint8_t* outFrame,
                                 size_t outMaxLen,
                                 size_t& outFrameLen,
                                 uint32_t* outSeqUsed) {
    outFrameLen = 0;
    if (!initialized_ || localBootEpoch_ == 0U) {
        return false;
    }
    if (ptLen == 0 || ptLen > protocol::kMaxPlaintextSize || !plaintext || !outFrame) {
        return false;
    }
    const size_t totalLen = protocol::kHeaderSize + ptLen + protocol::kGcmTagSize;
    if (outMaxLen < totalLen) {
        return false;
    }
    if (txSeqNum_ == 0xFFFFFFFFUL) {
        // Refuse to wrap seqNum under the same bootEpoch (nonce exhaustion guard)
        return false;
    }

    const uint32_t nextSeq = txSeqNum_ + 1U;
    protocol::PacketHeader hdr{};
    hdr.magic0 = protocol::kMagicByte0;
    hdr.magic1 = protocol::kMagicByte1;
    hdr.version = protocol::kProtocolVersion;
    hdr.msgType = msgType;
    hdr.srcNodeId = localNodeId_;
    hdr.dstNodeId = peerNodeId_;
    hdr.bootEpoch = localBootEpoch_;
    hdr.seqNum = nextSeq;

    if (!protocol::encodeHeader(hdr, outFrame, protocol::kHeaderSize)) {
        return false;
    }

    uint8_t nonce[protocol::kNonceSize];
    protocol::buildNonce(localNodeId_, localBootEpoch_, nextSeq,
                         static_cast<uint8_t>(msgType), nonce);

    uint8_t* ctPtr = outFrame + protocol::kHeaderSize;
    uint8_t* tagPtr = ctPtr + ptLen;

    const bool ok = crypto_.aes256GcmEncrypt(
        txKey_, nonce,
        outFrame, protocol::kHeaderSize, // Header authenticated as AAD
        plaintext, ptLen,
        ctPtr, tagPtr);

    secureZero(nonce, sizeof(nonce));
    if (!ok) {
        secureZero(outFrame, totalLen);
        return false;
    }

    txSeqNum_ = nextSeq;
    outFrameLen = totalLen;
    if (outSeqUsed) {
        *outSeqUsed = nextSeq;
    }
    return true;
}

UnprotectStatus SecureChannel::unprotectFrame(const uint8_t* frame,
                                              size_t frameLen,
                                              protocol::PacketHeader& outHdr,
                                              uint8_t* outPlaintext,
                                              size_t outPlaintextMax,
                                              size_t& outPlaintextLen,
                                              bool* outPeerEpochAdvanced) {
    outPlaintextLen = 0;
    if (outPeerEpochAdvanced) {
        *outPeerEpochAdvanced = false;
    }
    if (!initialized_) {
        return UnprotectStatus::kNotInitialized;
    }
    if (!frame || !outPlaintext ||
        frameLen <= (protocol::kHeaderSize + protocol::kGcmTagSize) ||
        frameLen > protocol::kMaxFrameSize) {
        return UnprotectStatus::kMalformedFrame;
    }

    if (!protocol::decodeHeader(frame, protocol::kHeaderSize, outHdr)) {
        return UnprotectStatus::kMalformedFrame;
    }
    if (outHdr.srcNodeId != peerNodeId_) {
        return UnprotectStatus::kUnknownSender;
    }
    if (outHdr.dstNodeId != localNodeId_) {
        return UnprotectStatus::kWrongRecipient;
    }

    const size_t ctLen = frameLen - protocol::kHeaderSize - protocol::kGcmTagSize;
    if (ctLen == 0 || ctLen > outPlaintextMax) {
        return UnprotectStatus::kMalformedFrame;
    }

    if (!rxReplay_.canAccept(outHdr.bootEpoch, outHdr.seqNum)) {
        return UnprotectStatus::kReplayOrStaleSeq;
    }

    uint8_t nonce[protocol::kNonceSize];
    protocol::buildNonce(outHdr.srcNodeId, outHdr.bootEpoch, outHdr.seqNum,
                         static_cast<uint8_t>(outHdr.msgType), nonce);

    const uint8_t* ctPtr = frame + protocol::kHeaderSize;
    const uint8_t* tagPtr = ctPtr + ctLen;

    const bool decOk = crypto_.aes256GcmDecrypt(
        rxKey_, nonce,
        frame, protocol::kHeaderSize,
        ctPtr, ctLen,
        tagPtr, outPlaintext);

    secureZero(nonce, sizeof(nonce));
    if (!decOk) {
        secureZero(outPlaintext, outPlaintextMax);
        return UnprotectStatus::kAuthTagFailed;
    }

    // Mutate replay window ONLY after AEAD authentication succeeded
    if (!rxReplay_.commitAccepted(outHdr.bootEpoch, outHdr.seqNum, outPeerEpochAdvanced)) {
        secureZero(outPlaintext, outPlaintextMax);
        return UnprotectStatus::kReplayOrStaleSeq;
    }

    outPlaintextLen = ctLen;
    return UnprotectStatus::kOk;
}

} // namespace security
} // namespace mscb
