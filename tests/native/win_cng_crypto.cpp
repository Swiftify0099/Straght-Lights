#include "win_cng_crypto.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

namespace mscb {
namespace test {

namespace {
using NTSTATUS_T = LONG;
using BCRYPT_ALG_HANDLE_T = PVOID;
using BCRYPT_KEY_HANDLE_T = PVOID;
using BCRYPT_HASH_HANDLE_T = PVOID;

static constexpr ULONG kHmacAlgFlag = 0x00000008UL;
static constexpr ULONG kAuthModeInfoVersion = 1UL;
static constexpr NTSTATUS_T kStatusSuccess = 0L;

struct AuthCipherModeInfo {
    ULONG cbSize;
    ULONG dwInfoVersion;
    PUCHAR pbNonce;
    ULONG cbNonce;
    PUCHAR pbAuthData;
    ULONG cbAuthData;
    PUCHAR pbTag;
    ULONG cbTag;
    PUCHAR pbMacContext;
    ULONG cbMacContext;
    ULONG cbAAD;
    ULONGLONG cbData;
    ULONG dwFlags;
};

using FnOpenAlg = NTSTATUS_T(WINAPI*)(BCRYPT_ALG_HANDLE_T*, LPCWSTR, LPCWSTR, ULONG);
using FnCloseAlg = NTSTATUS_T(WINAPI*)(BCRYPT_ALG_HANDLE_T, ULONG);
using FnSetProp = NTSTATUS_T(WINAPI*)(PVOID, LPCWSTR, PUCHAR, ULONG, ULONG);
using FnGenSymKey = NTSTATUS_T(WINAPI*)(BCRYPT_ALG_HANDLE_T, BCRYPT_KEY_HANDLE_T*, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
using FnDestroyKey = NTSTATUS_T(WINAPI*)(BCRYPT_KEY_HANDLE_T);
using FnEncrypt = NTSTATUS_T(WINAPI*)(BCRYPT_KEY_HANDLE_T, PUCHAR, ULONG, PVOID, PUCHAR, ULONG, PUCHAR, ULONG, ULONG*, ULONG);
using FnDecrypt = NTSTATUS_T(WINAPI*)(BCRYPT_KEY_HANDLE_T, PUCHAR, ULONG, PVOID, PUCHAR, ULONG, PUCHAR, ULONG, ULONG*, ULONG);
using FnCreateHash = NTSTATUS_T(WINAPI*)(BCRYPT_ALG_HANDLE_T, BCRYPT_HASH_HANDLE_T*, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
using FnHashData = NTSTATUS_T(WINAPI*)(BCRYPT_HASH_HANDLE_T, PUCHAR, ULONG, ULONG);
using FnFinishHash = NTSTATUS_T(WINAPI*)(BCRYPT_HASH_HANDLE_T, PUCHAR, ULONG, ULONG);
using FnDestroyHash = NTSTATUS_T(WINAPI*)(BCRYPT_HASH_HANDLE_T);

struct BcryptApi {
    HMODULE mod = nullptr;
    FnOpenAlg openAlg = nullptr;
    FnCloseAlg closeAlg = nullptr;
    FnSetProp setProp = nullptr;
    FnGenSymKey genSymKey = nullptr;
    FnDestroyKey destroyKey = nullptr;
    FnEncrypt encrypt = nullptr;
    FnDecrypt decrypt = nullptr;
    FnCreateHash createHash = nullptr;
    FnHashData hashData = nullptr;
    FnFinishHash finishHash = nullptr;
    FnDestroyHash destroyHash = nullptr;
    BCRYPT_ALG_HANDLE_T aesGcmAlg = nullptr;
    BCRYPT_ALG_HANDLE_T hmacSha256Alg = nullptr;
    bool ready = false;
};

BcryptApi& api() {
    static BcryptApi inst;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        inst.mod = LoadLibraryA("bcrypt.dll");
        if (inst.mod) {
            inst.openAlg = reinterpret_cast<FnOpenAlg>(GetProcAddress(inst.mod, "BCryptOpenAlgorithmProvider"));
            inst.closeAlg = reinterpret_cast<FnCloseAlg>(GetProcAddress(inst.mod, "BCryptCloseAlgorithmProvider"));
            inst.setProp = reinterpret_cast<FnSetProp>(GetProcAddress(inst.mod, "BCryptSetProperty"));
            inst.genSymKey = reinterpret_cast<FnGenSymKey>(GetProcAddress(inst.mod, "BCryptGenerateSymmetricKey"));
            inst.destroyKey = reinterpret_cast<FnDestroyKey>(GetProcAddress(inst.mod, "BCryptDestroyKey"));
            inst.encrypt = reinterpret_cast<FnEncrypt>(GetProcAddress(inst.mod, "BCryptEncrypt"));
            inst.decrypt = reinterpret_cast<FnDecrypt>(GetProcAddress(inst.mod, "BCryptDecrypt"));
            inst.createHash = reinterpret_cast<FnCreateHash>(GetProcAddress(inst.mod, "BCryptCreateHash"));
            inst.hashData = reinterpret_cast<FnHashData>(GetProcAddress(inst.mod, "BCryptHashData"));
            inst.finishHash = reinterpret_cast<FnFinishHash>(GetProcAddress(inst.mod, "BCryptFinishHash"));
            inst.destroyHash = reinterpret_cast<FnDestroyHash>(GetProcAddress(inst.mod, "BCryptDestroyHash"));

            if (inst.openAlg && inst.closeAlg && inst.setProp && inst.genSymKey &&
                inst.destroyKey && inst.encrypt && inst.decrypt &&
                inst.createHash && inst.hashData && inst.finishHash && inst.destroyHash) {
                if (inst.openAlg(&inst.aesGcmAlg, L"AES", nullptr, 0) == kStatusSuccess &&
                    inst.openAlg(&inst.hmacSha256Alg, L"SHA256", nullptr, kHmacAlgFlag) == kStatusSuccess) {
                    const wchar_t mode[] = L"ChainingModeGCM";
                    if (inst.setProp(inst.aesGcmAlg, L"ChainingMode",
                                     reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(mode)),
                                     sizeof(mode), 0) == kStatusSuccess) {
                        inst.ready = true;
                    }
                }
            }
        }
    }
    return inst;
}
} // namespace

WinCngCryptoBackend::WinCngCryptoBackend() {
    (void)api();
}

WinCngCryptoBackend::~WinCngCryptoBackend() = default;

bool WinCngCryptoBackend::hmacSha256(const uint8_t* key, size_t keyLen,
                                     const uint8_t* data, size_t dataLen,
                                     uint8_t outMac[32]) const {
    auto& a = api();
    if (!a.ready || !key || keyLen == 0 || !outMac || (dataLen > 0 && !data)) {
        return false;
    }
    BCRYPT_HASH_HANDLE_T hHash = nullptr;
    if (a.createHash(a.hmacSha256Alg, &hHash, nullptr, 0,
                     const_cast<PUCHAR>(key), static_cast<ULONG>(keyLen), 0) != kStatusSuccess) {
        return false;
    }
    bool ok = true;
    if (dataLen > 0) {
        ok = (a.hashData(hHash, const_cast<PUCHAR>(data), static_cast<ULONG>(dataLen), 0) == kStatusSuccess);
    }
    if (ok) {
        ok = (a.finishHash(hHash, outMac, 32, 0) == kStatusSuccess);
    }
    a.destroyHash(hHash);
    return ok;
}

bool WinCngCryptoBackend::aes256GcmEncrypt(const uint8_t key[32],
                                          const uint8_t nonce[12],
                                          const uint8_t* aad, size_t aadLen,
                                          const uint8_t* plaintext, size_t ptLen,
                                          uint8_t* outCiphertext,
                                          uint8_t outTag[16]) const {
    auto& a = api();
    if (!a.ready || !key || !nonce || !outTag || (ptLen > 0 && (!plaintext || !outCiphertext))) {
        return false;
    }
    BCRYPT_KEY_HANDLE_T hKey = nullptr;
    if (a.genSymKey(a.aesGcmAlg, &hKey, nullptr, 0,
                    const_cast<PUCHAR>(key), 32, 0) != kStatusSuccess) {
        return false;
    }

    AuthCipherModeInfo info{};
    info.cbSize = sizeof(info);
    info.dwInfoVersion = kAuthModeInfoVersion;
    info.pbNonce = const_cast<PUCHAR>(nonce);
    info.cbNonce = 12;
    info.pbAuthData = const_cast<PUCHAR>(aad);
    info.cbAuthData = static_cast<ULONG>(aadLen);
    info.pbTag = outTag;
    info.cbTag = 16;

    ULONG written = 0;
    const NTSTATUS_T st = a.encrypt(
        hKey,
        const_cast<PUCHAR>(plaintext), static_cast<ULONG>(ptLen),
        &info,
        nullptr, 0,
        outCiphertext, static_cast<ULONG>(ptLen),
        &written, 0);

    a.destroyKey(hKey);
    return st == kStatusSuccess && written == ptLen;
}

bool WinCngCryptoBackend::aes256GcmDecrypt(const uint8_t key[32],
                                          const uint8_t nonce[12],
                                          const uint8_t* aad, size_t aadLen,
                                          const uint8_t* ciphertext, size_t ctLen,
                                          const uint8_t tag[16],
                                          uint8_t* outPlaintext) const {
    auto& a = api();
    if (!a.ready || !key || !nonce || !tag || (ctLen > 0 && (!ciphertext || !outPlaintext))) {
        return false;
    }
    BCRYPT_KEY_HANDLE_T hKey = nullptr;
    if (a.genSymKey(a.aesGcmAlg, &hKey, nullptr, 0,
                    const_cast<PUCHAR>(key), 32, 0) != kStatusSuccess) {
        return false;
    }

    uint8_t tagCopy[16];
    memcpy(tagCopy, tag, 16);

    AuthCipherModeInfo info{};
    info.cbSize = sizeof(info);
    info.dwInfoVersion = kAuthModeInfoVersion;
    info.pbNonce = const_cast<PUCHAR>(nonce);
    info.cbNonce = 12;
    info.pbAuthData = const_cast<PUCHAR>(aad);
    info.cbAuthData = static_cast<ULONG>(aadLen);
    info.pbTag = tagCopy;
    info.cbTag = 16;

    ULONG written = 0;
    const NTSTATUS_T st = a.decrypt(
        hKey,
        const_cast<PUCHAR>(ciphertext), static_cast<ULONG>(ctLen),
        &info,
        nullptr, 0,
        outPlaintext, static_cast<ULONG>(ctLen),
        &written, 0);

    a.destroyKey(hKey);
    if (st != kStatusSuccess && outPlaintext && ctLen > 0) {
        mscb::security::secureZero(outPlaintext, ctLen);
    }
    return st == kStatusSuccess && written == ctLen;
}

} // namespace test
} // namespace mscb
#endif
