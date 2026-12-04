#pragma once
/**
 * @file secrets.example.h
 * @brief Example secrets template for MSCB Smart Pole Phase 1.
 *
 * Copy to `config/secrets.h` (which is gitignored) and populate with real
 * installation-specific values. NEVER commit `config/secrets.h` to Git.
 *
 * Generate a cryptographically random 256-bit (32-byte) master key using:
 *   python tools/generate_keys.py
 */

#include <stdint.h>

// ---------------------------------------------------------------------------
// Wi-Fi Initial Provisioning Fallback (Gateway Only)
// Used only if NVS has no stored credentials yet. Prefer provisioning via
// the protected local AP setup portal before field deployment.
// ---------------------------------------------------------------------------
#define MSCB_DEFAULT_WIFI_SSID "REPLACE_WITH_WIFI_SSID"
#define MSCB_DEFAULT_WIFI_PASS "REPLACE_WITH_WIFI_PASSWORD"

// Protected local setup portal credentials (used on Gateway AP when
// unprovisioned)
#define MSCB_SETUP_AP_SSID "MSCB-GW-SETUP"
#define MSCB_SETUP_AP_PASS "REPLACE_WITH_MIN_8_CHAR_AP_PASS"
#define MSCB_SETUP_PORTAL_PIN "REPLACE_WITH_SETUP_PIN"

// ---------------------------------------------------------------------------
// Telegram Bot API Configuration (Gateway Only)
// ---------------------------------------------------------------------------
#define MSCB_TELEGRAM_BOT_TOKEN "REPLACE_WITH_TELEGRAM_BOT_TOKEN"

// Authorized administrator Telegram numeric user IDs (private chat only).
// Replace with your real Telegram user ID(s) from @userinfobot.
static const int64_t MSCB_TELEGRAM_ADMIN_IDS[] = {0LL};
#define MSCB_TELEGRAM_ADMIN_COUNT 1

// ---------------------------------------------------------------------------
// LoRa Installation Master Key (32 bytes = 256 bits)
// MUST be identical on Gateway and Pole for the same installation, generated
// from a CSPRNG (never hardcoded in shared source or committed to Git).
// Device-specific encryption/auth keys are derived via HKDF-SHA256.
// Replace with output of: python tools/generate_keys.py
// ---------------------------------------------------------------------------
static const uint8_t MSCB_LORA_MASTER_KEY[32] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// Unique installation ID salt (16 bytes) used in HKDF-SHA256 key derivation
// Replace with output of: python tools/generate_keys.py
static const uint8_t MSCB_INSTALLATION_SALT[16] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// Monotonic boot epoch seed (optional override; runtime persists boot epoch in
// NVS)
#define MSCB_INITIAL_BOOT_EPOCH 1UL
