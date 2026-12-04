#pragma once
/**
 * @file crypto_backend.h
 * @brief Vetted cryptographic primitive interface (AES-256-GCM & HMAC-SHA256).
 *
 * Production ESP32/ESP32-S3 builds use ESP-IDF mbedTLS (`mbedtls_crypto_backend.cpp`).
 * Native automated tests use the Windows CNG (`bcrypt.dll`) test backend.
 * No custom cryptographic algorithms are permitted.
 */

#include <stddef.h>
#include <stdint.h>

namespace mscb {
namespace security {

class ICryptoBackend {
public:
    virtual ~ICryptoBackend() = default;

    virtual bool hmacSha256(const uint8_t* key, size_t keyLen,
                            const uint8_t* data, size_t dataLen,
                            uint8_t outMac[32]) const = 0;

    virtual bool aes256GcmEncrypt(const uint8_t key[32],
                                  const uint8_t nonce[12],
                                  const uint8_t* aad, size_t aadLen,
                                  const uint8_t* plaintext, size_t ptLen,
                                  uint8_t* outCiphertext,
                                  uint8_t outTag[16]) const = 0;

    virtual bool aes256GcmDecrypt(const uint8_t key[32],
                                  const uint8_t nonce[12],
                                  const uint8_t* aad, size_t aadLen,
                                  const uint8_t* ciphertext, size_t ctLen,
                                  const uint8_t tag[16],
                                  uint8_t* outPlaintext) const = 0;
};

inline void secureZero(void* ptr, size_t len) {
    if (!ptr || len == 0) {
        return;
    }
    volatile uint8_t* p = reinterpret_cast<volatile uint8_t*>(ptr);
    while (len--) {
        *p++ = 0U;
    }
}

inline bool constantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len) {
    if (!a || !b) {
        return false;
    }
    uint8_t diff = 0U;
    for (size_t i = 0; i < len; ++i) {
        diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    }
    return diff == 0U;
}

} // namespace security
} // namespace mscb
