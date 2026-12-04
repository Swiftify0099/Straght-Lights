#pragma once
/**
 * @file win_cng_crypto.h
 * @brief Windows OS-native CNG (bcrypt.dll) backend for host-side unit/integration tests ONLY.
 *        Production ESP32/ESP32-S3 firmware uses MbedTlsCryptoBackend exclusively.
 */

#include "security/crypto_backend.h"

namespace mscb {
namespace test {

class WinCngCryptoBackend final : public mscb::security::ICryptoBackend {
public:
    WinCngCryptoBackend();
    ~WinCngCryptoBackend() override;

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

} // namespace test
} // namespace mscb
