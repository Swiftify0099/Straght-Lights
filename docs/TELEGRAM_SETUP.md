# Telegram Setup & UI Reference — Phase 1

## 1. Bot Provisioning

1. Create a bot with `@BotFather` on Telegram and obtain the Bot Token.
2. Retrieve your numeric Telegram User ID (e.g. via `@userinfobot`).
3. Copy `config/secrets.example.h` to `config/secrets.h` and set:
   - `MSCB_TELEGRAM_BOT_TOKEN`
   - `MSCB_TELEGRAM_ADMIN_IDS[]` and `MSCB_TELEGRAM_ADMIN_COUNT`
4. Never commit `config/secrets.h`, and never log the bot token in Serial output.

## 2. TLS & Connectivity Verification

- `Esp32TelegramTransport` uses `WiFiClientSecure` with pinned official Root CAs (`telegram_root_ca.h`: Go Daddy Root CA G2 + ISRG Root X1) and checks valid NTP UTC system time (`>= 2024-01-01`) before opening TLS connections.
- `setInsecure()` is **never** used.
- Bot connectivity is marked `ONLINE` only after `getMe` returns `ok == true` and `is_bot == true`.
- Updates are fetched using `getUpdates` with strict monotonic `offset = max(update_id) + 1` to avoid duplicate processing.
- HTTP `429` (`retry_after`) and transient network failures trigger bounded non-blocking backoff.

## 3. Commands & Inline Keyboard Mapping

All `callback_data` payloads are 1–64 bytes per Telegram Bot API rules. Every button has a registered handler in `TelegramBot::kButtonRoutes`.

### Text Commands
- `/start`: Main Menu
- `/status`: System Status (Wi-Fi, Telegram, LoRa, Pole)
- `/wifi`: Wi-Fi Settings
- `/help`: Help screen

### Main Menu (`m:main`)
- `💡 Light Control` (`m:light`) | `📡 Pole Connection` (`m:pole`)
- `📶 Wi-Fi Settings` (`m:wifi`) | `📊 System Status` (`m:stat`)
- `🔄 Refresh` (`a:ref_main`) | `ℹ️ Help` (`m:help`)

### Light Control (`m:light`)
- `🟢 LIGHT ON` (`c:on`) | `🔴 LIGHT OFF` (`c:off`)
- `🔄 REFRESH STATUS` (`c:stat`) | `⬅️ BACK` (`m:main`)

### Pole Connection (`m:pole`)
- `📡 Connection Status` (`p:stat`) | `🔍 Test Communication` (`p:test`)
- `🔄 Refresh` (`p:ref`) | `⬅️ BACK` (`m:main`)

### Wi-Fi Settings (`m:wifi`)
- `📶 Wi-Fi Status` (`w:stat`) | `🔄 Change Wi-Fi` (`w:chg`)
- `✏️ Change SSID` (`w:ssid`) | `🔐 Change Password` (`w:pass`)
- `⬅️ BACK` (`m:main`)

### Wi-Fi Confirmation (`w:confirm` / `w:cancel`)
- `✅ Confirm & Apply` (`w:confirm`) | `❌ Cancel` (`w:cancel`)
