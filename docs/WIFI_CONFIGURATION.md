# Wi-Fi Configuration & Safe Credential Replacement

## 1. Non-Blocking Station Management

`WifiManager` (`firmware/gateway/src/wifi/wifi_manager.cpp`) drives ESP32-S3 Wi-Fi in non-blocking state transitions:
- `kUnprovisionedPortal` → `kConnecting` → `kConnected` ↔ `kDisconnectedBackoff` ↔ `kVerifyingPending`
- Tracks SSID, RSSI (dBm), IPv4 address, reconnect count, and sanitized error codes.
- Wi-Fi passwords are **never** logged to Serial, echoed in Telegram replies, or included in error strings.

## 2. Initial Provisioning (Protected Local Setup Portal)

When no valid Wi-Fi credentials exist in NVS or `config/secrets.h`:
1. Gateway starts a WPA2-protected SoftAP (`MSCB_SETUP_AP_SSID` / `MSCB_SETUP_AP_PASS`).
2. Administrator connects locally, opens `http://192.168.4.1/`, and authenticates with `MSCB_SETUP_PORTAL_PIN` (`constantTimeEqual`).
3. Submitted SSID/password are validated and verified via `beginPendingReplacement`.

## 3. Protected Telegram Wi-Fi Credential Replacement & Rollback

Flow: `Wi-Fi Settings` → `Change Wi-Fi` (or `Change SSID` / `Change Password`) → `Enter SSID` → `Enter Password` → `Confirm`.

Safeguards:
1. Allowed **only** for authorized admin user IDs in a **private** chat (`chat.type == "private"`).
2. Gateway issues a best-effort `deleteMessage` on the user's password message (explicitly noting this does not guarantee removal from Telegram's chat history).
3. Password is never echoed in the confirmation prompt and is wiped from wizard RAM (`secureZero`) immediately upon confirmation or cancellation.
4. Current working Wi-Fi credentials are preserved as a rollback backup while new credentials are saved as pending.
5. Gateway connects to the pending network and verifies **both** Wi-Fi IP acquisition and live Telegram `getMe` reachability.
6. New credentials are committed to NVS **only** after verification succeeds; on authentication failure, SSID not found, timeout, or Telegram verification failure, Gateway automatically rolls back to the last known working credentials and reports the real outcome.

## 4. NVS Encryption Status

- Credentials are stored in ESP32 NVS (`Preferences` namespace `mscb_gw`).
- **Enabled in Arduino build**: Standard ESP32 NVS partition storage.
- **Pending hardware eFuse provisioning**: Hardware-backed NVS encryption (`CONFIG_NVS_ENCRYPTION` + `nvs_key` partition + ESP32-S3 Flash Encryption eFuses) requires an ESP-IDF production provisioning step and is not enabled automatically by Arduino-ESP32 default builds.
