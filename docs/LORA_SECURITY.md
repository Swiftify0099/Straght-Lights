# LoRa Security Architecture — Phase 1

## 1. Cryptographic Primitives (No Custom Crypto)

- **AEAD Cipher**: **AES-256-GCM** via ESP-IDF `mbedTLS` (`mbedtls_gcm_crypt_and_tag` / `mbedtls_gcm_auth_decrypt`).
- **Key Derivation**: **RFC 5869 HKDF-SHA256** via `mbedtls_md_hmac(MBEDTLS_MD_SHA256)`.
- **Directional Key Separation**:
  - Gateway → Pole key: `HKDF(salt, masterKey, "MSCB-PH1-AEAD-KEY" || gwId || poleId)`
  - Pole → Gateway key: `HKDF(salt, masterKey, "MSCB-PH1-AEAD-KEY" || poleId || gwId)`
- All-zero master keys are rejected at initialization.

## 2. Wire Frame Layout

```text
[ Header (16 bytes, plaintext AAD) ] [ Ciphertext (12 or 24 bytes) ] [ GCM Tag (16 bytes) ]
```

Header fields (authenticated as AES-GCM Additional Authenticated Data):
- `magic[2]` = `{'M', 'P'}`
- `version` = `1`
- `msgType` (`CMD=0x01`, `ACK=0x02`)
- `srcNodeId` (`uint16_t` LE)
- `dstNodeId` (`uint16_t` LE)
- `bootEpoch` (`uint32_t` LE)
- `seqNum` (`uint32_t` LE)

## 3. Nonce Uniqueness Across Reboots & Power Loss

The 96-bit (12-byte) AES-GCM nonce is constructed deterministically as:
`srcNodeId (2B) || bootEpoch (4B) || seqNum (4B) || msgType (1B) || domainSep (1B)`

1. At every boot, before LoRa TX is enabled, each node reads `bootEpoch` from NVS, increments it (`bootEpoch + 1`), and commits it back to NVS synchronously.
2. If NVS fails to advance `bootEpoch`, LoRa TX stays disabled (fail-closed) to prevent nonce reuse.
3. Within a boot session, `seqNum` increments strictly monotonically (`1, 2, ...`) per encryption and refuses wraparound at `0xFFFFFFFF`.

## 4. Anti-Replay & Duplicate Command Protection

- Incoming frames are verified by header checks (`srcNodeId`, `dstNodeId`) and **AEAD tag authentication before mutating the replay window**, preventing unauthenticated epoch-poisoning attacks.
- `ReplayWindow` rejects `bootEpoch == 0`, `seqNum == 0`, any `bootEpoch < persistedPeerMinEpoch`, and any already-seen or out-of-window `seqNum`.
- When a peer legitimately reboots (`bootEpoch > lastEpoch` with valid GCM tag), the new epoch is persisted to NVS.
- `PoleCommandProcessor` maintains a 16-entry `DuplicateCommandCache` keyed by `commandId` so LoRa retries (same `commandId`, new `seqNum`) never re-actuate the relay while still returning an authenticated ACK.

## 5. Key Provisioning & Storage Notes

1. Generate a 256-bit key and 128-bit salt with `python tools/generate_keys.py`.
2. Store them in `config/secrets.h` (gitignored) when flashing Gateway and Pole.
3. Keys are never transmitted over LoRa and never printed to Serial logs.
4. **Hardware security status**: Software AEAD + HKDF + NVS epoch persistence are **implemented**; ESP32-S3/ESP32 eFuse Flash Encryption and Secure Boot v2 require one-time production eFuse burning in ESP-IDF and remain pending for field production units.
