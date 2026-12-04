#if defined(ARDUINO) || defined(ESP_PLATFORM)

#include "mbedtls_crypto_backend.h"
#include <string.h>

#if __has_include(<mbedtls/gcm.h>)
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>

namespace mscb {
namespace security {

bool MbedTlsCryptoBackend::hmacSha256(const uint8_t* key, size_t keyLen,
                                      const uint8_t* data, size_t dataLen,
                                      uint8_t outMac[32]) const {
    if (!key || keyLen == 0 || (!data && dataLen > 0) || !outMac) {
        return false;
    }
    const mbedtls_md_info_t* mdInfo = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!mdInfo) {
        return false;
    }
    const int rc = mbedtls_md_hmac(mdInfo, key, keyLen, data, dataLen, outMac);
    return rc == 0;
}

bool MbedTlsCryptoBackend::aes256GcmEncrypt(const uint8_t key[32],
                                            const uint8_t nonce[12],
                                            const uint8_t* aad, size_t aadLen,
                                            const uint8_t* plaintext, size_t ptLen,
                                            uint8_t* outCiphertext,
                                            uint8_t outTag[16]) const {
    if (!key || !nonce || !outTag || (ptLen > 0 && (!plaintext || !outCiphertext))) {
        return false;
    }
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int rc = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (rc == 0) {
        rc = mbedtls_gcm_crypt_and_tag(
            &ctx,
            MBEDTLS_GCM_ENCRYPT,
            ptLen,
            nonce,
            12,
            aad,
            aadLen,
            plaintext,
            outCiphertext,
            16,
            outTag);
    }
    mbedtls_gcm_free(&ctx);
    return rc == 0;
}

bool MbedTlsCryptoBackend::aes256GcmDecrypt(const uint8_t key[32],
                                            const uint8_t nonce[12],
                                            const uint8_t* aad, size_t aadLen,
                                            const uint8_t* ciphertext, size_t ctLen,
                                            const uint8_t tag[16],
                                            uint8_t* outPlaintext) const {
    if (!key || !nonce || !tag || (ctLen > 0 && (!ciphertext || !outPlaintext))) {
        return false;
    }
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int rc = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (rc == 0) {
        rc = mbedtls_gcm_auth_decrypt(
            &ctx,
            ctLen,
            nonce,
            12,
            aad,
            aadLen,
            tag,
            16,
            ciphertext,
            outPlaintext);
    }
    mbedtls_gcm_free(&ctx);
    if (rc != 0 && outPlaintext && ctLen > 0) {
        mbedtls_platform_zeroize(outPlaintext, ctLen);
    }
    return rc == 0;
}

} // namespace security
} // namespace mscb

#elif __has_include(<psa/crypto.h>)
// ESP-IDF 5.5+ / mbedTLS 4.0+ TF-PSA-Crypto backend (used by Arduino ESP32 core 4.x)
#include <psa/crypto.h>

namespace mscb {
namespace security {

namespace {
bool ensurePsaInit() {
    static bool initialized = false;
    if (!initialized) {
        initialized = (psa_crypto_init() == PSA_SUCCESS);
    }
    return initialized;
}
} // namespace

bool MbedTlsCryptoBackend::hmacSha256(const uint8_t* key, size_t keyLen,
                                      const uint8_t* data, size_t dataLen,
                                      uint8_t outMac[32]) const {
    if (!ensurePsaInit() || !key || keyLen == 0 || (!data && dataLen > 0) || !outMac) {
        return false;
    }
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attr, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    psa_set_key_type(&attr, PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&attr, keyLen * 8U);

    mbedtls_svc_key_id_t keyId = MBEDTLS_SVC_KEY_ID_INIT;
    if (psa_import_key(&attr, key, keyLen, &keyId) != PSA_SUCCESS) {
        return false;
    }

    size_t macLen = 0;
    const psa_status_t st = psa_mac_compute(
        keyId, PSA_ALG_HMAC(PSA_ALG_SHA_256),
        data, dataLen, outMac, 32, &macLen);
    psa_destroy_key(keyId);
    return (st == PSA_SUCCESS) && (macLen == 32);
}

bool MbedTlsCryptoBackend::aes256GcmEncrypt(const uint8_t key[32],
                                            const uint8_t nonce[12],
                                            const uint8_t* aad, size_t aadLen,
                                            const uint8_t* plaintext, size_t ptLen,
                                            uint8_t* outCiphertext,
                                            uint8_t outTag[16]) const {
    if (!ensurePsaInit() || !key || !nonce || !outTag || ptLen > 128U ||
        (ptLen > 0 && (!plaintext || !outCiphertext))) {
        return false;
    }
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_ENCRYPT);
    psa_set_key_algorithm(&attr, PSA_ALG_GCM);
    psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attr, 256);

    mbedtls_svc_key_id_t keyId = MBEDTLS_SVC_KEY_ID_INIT;
    if (psa_import_key(&attr, key, 32, &keyId) != PSA_SUCCESS) {
        return false;
    }

    uint8_t tmp[128 + 16];
    size_t outLen = 0;
    const psa_status_t st = psa_aead_encrypt(
        keyId, PSA_ALG_GCM,
        nonce, 12,
        aad, aadLen,
        plaintext, ptLen,
        tmp, sizeof(tmp), &outLen);
    psa_destroy_key(keyId);

    if (st != PSA_SUCCESS || outLen != (ptLen + 16U)) {
        secureZero(tmp, sizeof(tmp));
        return false;
    }
    if (ptLen > 0) {
        memcpy(outCiphertext, tmp, ptLen);
    }
    memcpy(outTag, tmp + ptLen, 16);
    secureZero(tmp, sizeof(tmp));
    return true;
}

bool MbedTlsCryptoBackend::aes256GcmDecrypt(const uint8_t key[32],
                                            const uint8_t nonce[12],
                                            const uint8_t* aad, size_t aadLen,
                                            const uint8_t* ciphertext, size_t ctLen,
                                            const uint8_t tag[16],
                                            uint8_t* outPlaintext) const {
    if (!ensurePsaInit() || !key || !nonce || !tag || ctLen > 128U ||
        (ctLen > 0 && (!ciphertext || !outPlaintext))) {
        return false;
    }
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attr, PSA_ALG_GCM);
    psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attr, 256);

    mbedtls_svc_key_id_t keyId = MBEDTLS_SVC_KEY_ID_INIT;
    if (psa_import_key(&attr, key, 32, &keyId) != PSA_SUCCESS) {
        return false;
    }

    uint8_t tmp[128 + 16];
    if (ctLen > 0) {
        memcpy(tmp, ciphertext, ctLen);
    }
    memcpy(tmp + ctLen, tag, 16);

    size_t outLen = 0;
    const psa_status_t st = psa_aead_decrypt(
        keyId, PSA_ALG_GCM,
        nonce, 12,
        aad, aadLen,
        tmp, ctLen + 16U,
        outPlaintext, ctLen, &outLen);
    psa_destroy_key(keyId);
    secureZero(tmp, sizeof(tmp));

    if (st != PSA_SUCCESS || outLen != ctLen) {
        if (outPlaintext && ctLen > 0) {
            secureZero(outPlaintext, ctLen);
        }
        return false;
    }
    return true;
}

} // namespace security
} // namespace mscb

#else
#error "No mbedTLS GCM or PSA Crypto header available"
#endif

#endif
