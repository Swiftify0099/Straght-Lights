#pragma once
/**
 * @file key_derivation.h
 * @brief RFC 5869 HKDF-SHA256 device-directional key derivation.
 */

#include "crypto_backend.h"
#include <stddef.h>
#include <stdint.h>

namespace mscb {
namespace security {

bool isAllZeroKey(const uint8_t* key, size_t len);

bool hkdfSha256(const ICryptoBackend& crypto,
                const uint8_t* salt, size_t saltLen,
                const uint8_t* ikm, size_t ikmLen,
                const uint8_t* info, size_t infoLen,
                uint8_t* outKey, size_t outLen);

bool deriveDirectionalKey(const ICryptoBackend& crypto,
                          const uint8_t masterKey[32],
                          const uint8_t salt[16],
                          uint16_t srcNodeId,
                          uint16_t dstNodeId,
                          uint8_t outDerivedKey[32]);

} // namespace security
} // namespace mscb
