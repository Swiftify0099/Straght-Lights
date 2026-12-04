#pragma once
/**
 * @file mbedtls_crypto_backend.h
 * @brief ESP-IDF mbedTLS implementation of ICryptoBackend (AES-256-GCM + HMAC-SHA256).
 */

#include "crypto_backend.h"

namespace mscb {
namespace security {

class MbedTlsCryptoBackend final : public ICryptoBackend {
public:
    bool hmacSha256(const uint8_t* key, size_t keyLen,
                    const uint8_t* data, size_t dataLen,
                    uint8_t outMac[32]) const override;

    bool aes256GcmEncrypt(const uint8_t key[32],
                          const uint8_t nonce[12],
                          const uint8_t* aad, size_t aadLen,
                          const uint8_t* plaintext, size_t ptLen,
                          uint8_t* outCiphertext,
                          uint8_t outTag[16]) const override;

    bool aes256GcmDecrypt(const uint8_t key[32],
                          const uint8_t nonce[12],
                          const uint8_t* aad, size_t aadLen,
                          const uint8_t* ciphertext, size_t ctLen,
                          const uint8_t tag[16],
                          uint8_t* outPlaintext) const override;
};

} // namespace security
} // namespace mscb
