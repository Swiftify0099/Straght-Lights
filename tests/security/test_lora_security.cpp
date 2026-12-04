#include "../native/test_harness.h"
#include "../native/win_cng_crypto.h"
#include "security/key_derivation.h"
#include "security/replay_protection.h"
#include "security/secure_channel.h"
#include "protocol/packet_codec.h"
#include <string.h>

using namespace mscb::security;
using namespace mscb::protocol;
using mscb::test::WinCngCryptoBackend;

namespace {
const uint8_t kTestMasterKey[32] = {
    0x60, 0x3D, 0xEB, 0x10, 0x15, 0xCA, 0x71, 0xBE,
    0x2B, 0x73, 0xAE, 0xF0, 0x85, 0x7D, 0x77, 0x81,
    0x1F, 0x35, 0x2C, 0x07, 0x3B, 0x61, 0x08, 0xD7,
    0x2D, 0x98, 0x10, 0xA3, 0x09, 0x14, 0xDF, 0xF4
};
const uint8_t kTestSalt[16] = {
    0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
    0x98, 0xA9, 0xBA, 0xCB, 0xDC, 0xED, 0xFE, 0x0F
};
} // namespace

MSCB_TEST(LoraSecurity, Rfc5869HkdfSha256TestVector1) {
    // RFC 5869 Appendix A.1 Test Case 1
    WinCngCryptoBackend crypto;
    const uint8_t ikm[22] = {
        0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,
        0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b,0x0b
    };
    const uint8_t salt[13] = {
        0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c
    };
    const uint8_t info[10] = {
        0xf0,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9
    };
    const uint8_t expectedOkm[42] = {
        0x3c,0xb2,0x5f,0x25,0xfa,0xac,0xd5,0x7a,0x90,0x43,0x4f,0x64,0xd0,0x36,
        0x2f,0x2a,0x2d,0x2d,0x0a,0x90,0xcf,0x1a,0x5a,0x4c,0x5d,0xb0,0x2d,0x56,
        0xec,0xc4,0xc5,0xbf,0x34,0x00,0x72,0x08,0xd5,0xb8,0x87,0x18,0x58,0x65
    };
    uint8_t actualOkm[42]{};
    EXPECT_TRUE(hkdfSha256(crypto, salt, sizeof(salt), ikm, sizeof(ikm),
                           info, sizeof(info), actualOkm, sizeof(actualOkm)));
    EXPECT_EQ(memcmp(actualOkm, expectedOkm, sizeof(expectedOkm)), 0);
}

MSCB_TEST(LoraSecurity, RejectAllZeroMasterKeyAndDeriveDirectionalKeys) {
    WinCngCryptoBackend crypto;
    uint8_t zeroKey[32]{};
    uint8_t derived1[32]{};
    uint8_t derived2[32]{};

    EXPECT_FALSE(deriveDirectionalKey(crypto, zeroKey, kTestSalt, 1, 2, derived1));
    EXPECT_TRUE(deriveDirectionalKey(crypto, kTestMasterKey, kTestSalt, 1, 2, derived1));
    EXPECT_TRUE(deriveDirectionalKey(crypto, kTestMasterKey, kTestSalt, 2, 1, derived2));
    // Directional keys MUST differ
    EXPECT_FALSE(memcmp(derived1, derived2, 32) == 0);
}

MSCB_TEST(LoraSecurity, ValidEncryptDecryptAndTamperRejections) {
    WinCngCryptoBackend crypto;
    SecureChannel gw(crypto);
    SecureChannel pole(crypto);

    EXPECT_TRUE(gw.init(kTestMasterKey, kTestSalt, 0x0001U, 0x0002U, 10U, 0U));
    EXPECT_TRUE(pole.init(kTestMasterKey, kTestSalt, 0x0002U, 0x0001U, 5U, 0U));

    CommandPayload cmd{1001UL, CommandCode::kLightOn, 0, 0, 1765000123UL};
    uint8_t pt[kCommandPayloadSize]{};
    EXPECT_TRUE(encodeCommandPayload(cmd, pt, sizeof(pt)));

    uint8_t frame[kMaxFrameSize]{};
    size_t frameLen = 0;
    EXPECT_TRUE(gw.protectFrame(MsgType::kCommand, pt, sizeof(pt), frame, sizeof(frame), frameLen));
    EXPECT_EQ(frameLen, kHeaderSize + kCommandPayloadSize + kGcmTagSize);

    // 1. Tampered ciphertext -> rejected with kAuthTagFailed
    uint8_t badCt[kMaxFrameSize];
    memcpy(badCt, frame, frameLen);
    badCt[kHeaderSize + 2] ^= 0x01U;
    PacketHeader outHdr{};
    uint8_t outPt[kMaxPlaintextSize]{};
    size_t outPtLen = 0;
    EXPECT_TRUE(pole.unprotectFrame(badCt, frameLen, outHdr, outPt, sizeof(outPt), outPtLen)
                == UnprotectStatus::kAuthTagFailed);

    // 2. Tampered authentication tag -> rejected
    uint8_t badTag[kMaxFrameSize];
    memcpy(badTag, frame, frameLen);
    badTag[frameLen - 1] ^= 0x80U;
    EXPECT_TRUE(pole.unprotectFrame(badTag, frameLen, outHdr, outPt, sizeof(outPt), outPtLen)
                == UnprotectStatus::kAuthTagFailed);

    // 3. Tampered header (AAD) -> rejected
    uint8_t badHdr[kMaxFrameSize];
    memcpy(badHdr, frame, frameLen);
    badHdr[8] ^= 0x01U; // flip bootEpoch bit in AAD
    EXPECT_TRUE(pole.unprotectFrame(badHdr, frameLen, outHdr, outPt, sizeof(outPt), outPtLen)
                == UnprotectStatus::kAuthTagFailed);

    // 4. Original untouched frame still succeeds (failed auth never poisoned replay window!)
    EXPECT_TRUE(pole.unprotectFrame(frame, frameLen, outHdr, outPt, sizeof(outPt), outPtLen)
                == UnprotectStatus::kOk);
    CommandPayload decCmd{};
    EXPECT_TRUE(decodeCommandPayload(outPt, outPtLen, decCmd));
    EXPECT_EQ(decCmd.commandId, 1001UL);
    EXPECT_TRUE(decCmd.cmdCode == CommandCode::kLightOn);

    // 5. Duplicate / Replayed exact frame -> rejected!
    EXPECT_TRUE(pole.unprotectFrame(frame, frameLen, outHdr, outPt, sizeof(outPt), outPtLen)
                == UnprotectStatus::kReplayOrStaleSeq);
}

MSCB_TEST(LoraSecurity, WrongKeyUnknownSenderAndWrongRecipientRejected) {
    WinCngCryptoBackend crypto;
    SecureChannel gw(crypto);
    SecureChannel poleWrongKey(crypto);
    SecureChannel poleOtherId(crypto);

    uint8_t wrongKey[32];
    memcpy(wrongKey, kTestMasterKey, 32);
    wrongKey[0] ^= 0xFFU;

    EXPECT_TRUE(gw.init(kTestMasterKey, kTestSalt, 0x0001U, 0x0002U, 1U, 0U));
    EXPECT_TRUE(poleWrongKey.init(wrongKey, kTestSalt, 0x0002U, 0x0001U, 1U, 0U));
    EXPECT_TRUE(poleOtherId.init(kTestMasterKey, kTestSalt, 0x0003U, 0x0001U, 1U, 0U));

    CommandPayload cmd{55UL, CommandCode::kCommTest, 0, 0, 0};
    uint8_t pt[kCommandPayloadSize]{};
    encodeCommandPayload(cmd, pt, sizeof(pt));

    uint8_t frame[kMaxFrameSize]{};
    size_t frameLen = 0;
    EXPECT_TRUE(gw.protectFrame(MsgType::kCommand, pt, sizeof(pt), frame, sizeof(frame), frameLen));

    PacketHeader outHdr{};
    uint8_t outPt[kMaxPlaintextSize]{};
    size_t outPtLen = 0;
    EXPECT_TRUE(poleWrongKey.unprotectFrame(frame, frameLen, outHdr, outPt, sizeof(outPt), outPtLen)
                == UnprotectStatus::kAuthTagFailed);
    EXPECT_TRUE(poleOtherId.unprotectFrame(frame, frameLen, outHdr, outPt, sizeof(outPt), outPtLen)
                == UnprotectStatus::kWrongRecipient);

    // Unknown sender
    uint8_t spoofedSender[kMaxFrameSize];
    memcpy(spoofedSender, frame, frameLen);
    spoofedSender[4] = 0x99U; // srcNodeId = 0x0099
    EXPECT_TRUE(poleWrongKey.unprotectFrame(spoofedSender, frameLen, outHdr, outPt, sizeof(outPt), outPtLen)
                == UnprotectStatus::kUnknownSender);
}

MSCB_TEST(LoraSecurity, NonceUniquenessAndEpochReplayProtectionAcrossReboot) {
    WinCngCryptoBackend crypto;
    SecureChannel gwBoot1(crypto);
    SecureChannel gwBoot2(crypto);
    SecureChannel pole(crypto);

    EXPECT_TRUE(gwBoot1.init(kTestMasterKey, kTestSalt, 0x0001U, 0x0002U, 1U, 0U));
    EXPECT_TRUE(pole.init(kTestMasterKey, kTestSalt, 0x0002U, 0x0001U, 1U, 0U));

    // Verify nonces differ across consecutive packets and across boot epochs
    uint8_t n1[kNonceSize]{}, n2[kNonceSize]{}, nReboot[kNonceSize]{};
    buildNonce(0x0001U, 1U, 1U, static_cast<uint8_t>(MsgType::kCommand), n1);
    buildNonce(0x0001U, 1U, 2U, static_cast<uint8_t>(MsgType::kCommand), n2);
    buildNonce(0x0001U, 2U, 1U, static_cast<uint8_t>(MsgType::kCommand), nReboot);
    EXPECT_FALSE(memcmp(n1, n2, kNonceSize) == 0);
    EXPECT_FALSE(memcmp(n1, nReboot, kNonceSize) == 0);

    CommandPayload cmd{77UL, CommandCode::kLightOff, 0, 0, 0};
    uint8_t pt[kCommandPayloadSize]{};
    encodeCommandPayload(cmd, pt, sizeof(pt));

    uint8_t fOld[kMaxFrameSize]{};
    size_t fOldLen = 0;
    EXPECT_TRUE(gwBoot1.protectFrame(MsgType::kCommand, pt, sizeof(pt), fOld, sizeof(fOld), fOldLen));

    PacketHeader outHdr{};
    uint8_t outPt[kMaxPlaintextSize]{};
    size_t outPtLen = 0;
    bool epochAdv = false;
    EXPECT_TRUE(pole.unprotectFrame(fOld, fOldLen, outHdr, outPt, sizeof(outPt), outPtLen, &epochAdv)
                == UnprotectStatus::kOk);
    EXPECT_TRUE(epochAdv);

    // Gateway reboots with incremented bootEpoch = 2
    EXPECT_TRUE(gwBoot2.init(kTestMasterKey, kTestSalt, 0x0001U, 0x0002U, 2U, 1U));
    uint8_t fNew[kMaxFrameSize]{};
    size_t fNewLen = 0;
    EXPECT_TRUE(gwBoot2.protectFrame(MsgType::kCommand, pt, sizeof(pt), fNew, sizeof(fNew), fNewLen));

    // Pole accepts epoch=2
    epochAdv = false;
    EXPECT_TRUE(pole.unprotectFrame(fNew, fNewLen, outHdr, outPt, sizeof(outPt), outPtLen, &epochAdv)
                == UnprotectStatus::kOk);
    EXPECT_TRUE(epochAdv);
    EXPECT_EQ(pole.peerEpoch(), 2U);

    // Old frame from epoch=1 MUST be rejected as stale replay!
    EXPECT_TRUE(pole.unprotectFrame(fOld, fOldLen, outHdr, outPt, sizeof(outPt), outPtLen, &epochAdv)
                == UnprotectStatus::kReplayOrStaleSeq);
}

MSCB_TEST(LoraSecurity, InvalidZeroSequenceAndOutOfWindowRejected) {
    ReplayWindow rw;
    rw.reset(0U);
    EXPECT_FALSE(rw.canAccept(1U, 0U));
    EXPECT_FALSE(rw.canAccept(0U, 1U));
    EXPECT_TRUE(rw.commitAccepted(1U, 100U));
    EXPECT_FALSE(rw.canAccept(1U, 100U)); // duplicate
    EXPECT_TRUE(rw.canAccept(1U, 99U));   // within 64-packet window
    EXPECT_FALSE(rw.canAccept(1U, 36U));  // >= 64 behind -> stale
}
