#include "key_derivation.h"
#include <string.h>

namespace mscb {
namespace security {

bool isAllZeroKey(const uint8_t* key, size_t len) {
    if (!key || len == 0) {
        return true;
    }
    uint8_t acc = 0U;
    for (size_t i = 0; i < len; ++i) {
        acc |= key[i];
    }
    return acc == 0U;
}

bool hkdfSha256(const ICryptoBackend& crypto,
                const uint8_t* salt, size_t saltLen,
                const uint8_t* ikm, size_t ikmLen,
                const uint8_t* info, size_t infoLen,
                uint8_t* outKey, size_t outLen) {
    if (!ikm || ikmLen == 0 || !outKey || outLen == 0 || outLen > (255U * 32U)) {
        return false;
    }

    uint8_t zeroSalt[32];
    memset(zeroSalt, 0, sizeof(zeroSalt));
    const uint8_t* actualSalt = (salt && saltLen > 0) ? salt : zeroSalt;
    const size_t actualSaltLen = (salt && saltLen > 0) ? saltLen : sizeof(zeroSalt);

    // Step 1: Extract -> PRK = HMAC-SHA256(salt, ikm)
    uint8_t prk[32];
    if (!crypto.hmacSha256(actualSalt, actualSaltLen, ikm, ikmLen, prk)) {
        secureZero(prk, sizeof(prk));
        return false;
    }

    // Step 2: Expand -> T(i) = HMAC-SHA256(PRK, T(i-1) | info | counter)
    uint8_t tPrev[32];
    size_t tPrevLen = 0;
    size_t generated = 0;
    uint8_t counter = 1;
    uint8_t inputBuf[32 + 128 + 1];

    if (infoLen > 128U) {
        secureZero(prk, sizeof(prk));
        return false;
    }

    while (generated < outLen) {
        size_t pos = 0;
        if (tPrevLen > 0) {
            memcpy(inputBuf + pos, tPrev, tPrevLen);
            pos += tPrevLen;
        }
        if (info && infoLen > 0) {
            memcpy(inputBuf + pos, info, infoLen);
            pos += infoLen;
        }
        inputBuf[pos++] = counter++;

        uint8_t tCurr[32];
        if (!crypto.hmacSha256(prk, sizeof(prk), inputBuf, pos, tCurr)) {
            secureZero(prk, sizeof(prk));
            secureZero(tPrev, sizeof(tPrev));
            secureZero(tCurr, sizeof(tCurr));
            secureZero(inputBuf, sizeof(inputBuf));
            return false;
        }

        size_t toCopy = outLen - generated;
        if (toCopy > sizeof(tCurr)) {
            toCopy = sizeof(tCurr);
        }
        memcpy(outKey + generated, tCurr, toCopy);
        generated += toCopy;

        memcpy(tPrev, tCurr, sizeof(tCurr));
        tPrevLen = sizeof(tCurr);
        secureZero(tCurr, sizeof(tCurr));
    }

    secureZero(prk, sizeof(prk));
    secureZero(tPrev, sizeof(tPrev));
    secureZero(inputBuf, sizeof(inputBuf));
    return true;
}

bool deriveDirectionalKey(const ICryptoBackend& crypto,
                          const uint8_t masterKey[32],
                          const uint8_t salt[16],
                          uint16_t srcNodeId,
                          uint16_t dstNodeId,
                          uint8_t outDerivedKey[32]) {
    if (!masterKey || !salt || !outDerivedKey) {
        return false;
    }
    if (isAllZeroKey(masterKey, 32)) {
        return false;
    }
    if (srcNodeId == 0 || dstNodeId == 0 || srcNodeId == dstNodeId) {
        return false;
    }

    // Domain-separated context string binding direction + node IDs
    uint8_t info[21];
    static const char kPrefix[] = "MSCB-PH1-AEAD-KEY"; // 17 bytes
    memcpy(info, kPrefix, 17);
    info[17] = static_cast<uint8_t>(srcNodeId & 0xFFU);
    info[18] = static_cast<uint8_t>((srcNodeId >> 8) & 0xFFU);
    info[19] = static_cast<uint8_t>(dstNodeId & 0xFFU);
    info[20] = static_cast<uint8_t>((dstNodeId >> 8) & 0xFFU);

    return hkdfSha256(crypto, salt, 16, masterKey, 32, info, sizeof(info), outDerivedKey, 32);
}

} // namespace security
} // namespace mscb
