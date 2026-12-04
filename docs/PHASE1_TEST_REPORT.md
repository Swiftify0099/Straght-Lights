# Phase 1 Test & Verification Report

**Date**: 2026-12-04  
**Scope**: Phase 1 Fresh Architecture (`gateway_esp32s3`, `pole_esp32`, `shared/`, `tests/`)

## 1. Firmware Build Results (PlatformIO Core 6.1.19, `espressif32 @ 8.0.0`, `framework-arduinoespressif32 @ 4.30312.261116 / 3.3.12`)

| Environment | Board / Target | Libraries | RAM Usage | Flash Usage | Status |
|---|---|---|---:|---:|---|
| `gateway_esp32s3` | `ESP32-S3-WROOM` (`N16R8`: 16 MB Flash, 8 MB OPI PSRAM, `qio_opi`) | `RadioLib @ 7.8.1`, `ArduinoJson @ 7.4.3` | 49,924 / 327,680 B (15.2%) | 1,108,414 / 6,553,600 B (16.9%) | **FIRMWARE BUILD PASSED** |
| `pole_esp32` | `ESP32-WROOM` (`esp32dev`: 4 MB Flash, `MSCB_RELAYS_LOCKED_DISABLED=1`) | `RadioLib @ 7.8.1`, `ArduinoJson @ 7.4.3` | 23,768 / 327,680 B (7.3%) | 350,195 / 1,310,720 B (26.7%) | **FIRMWARE BUILD PASSED** |

## 2. Automated Host Test Suite (`tools/run_tests.ps1`)

- **Total**: 32 passed, 0 failed, 0 skipped (compiled with `g++ -std=c++14 -Wall -Wextra`).
- **Suites**:
  - `Protocol` (4/4 passed): Header/Command/ACK binary codec roundtrips, invalid packet rejection, `deriveLightState` non-overclaiming check, verified `GPIO26` & `SF11` & `MSCB_RELAYS_LOCKED_DISABLED=1` constants.
  - `LoraSecurity` (6/6 passed): RFC 5869 HKDF-SHA256 Test Vector 1, all-zero master key rejection, directional key separation, AES-256-GCM tamper/tag/AAD rejection, wrong key / unknown sender / wrong recipient rejection, nonce uniqueness across boot epochs & sequences, stale epoch & sliding-window replay rejection.
  - `Wifi` (6/6 passed): Valid config & status tracking without password leakage, auth failure & timeout handling, non-blocking disconnect/reconnect, pending credential replacement commit after verification, automatic rollback on bad password / timeout / failed Telegram verification, unprovisioned protected setup portal startup.
  - `Telegram` (7/7 passed): `getMe` validation & real error reporting, monotonic `getUpdates` offset & duplicate `update_id` rejection, admin allowlist & unauthorized rejection, validation & execution of all 19 registered inline buttons, unknown & oversized (`>64 B`) / empty callback rejection, HTTP 429 `retry_after` & API backoff, private-chat-only Wi-Fi credential wizard with best-effort message deletion & zero password echo.
  - `Relay` (3/3 passed): Startup OFF (`GPIO26=HIGH`) & `MSCB_RELAYS_LOCKED_DISABLED=1` enforcement, Active-LOW ON/OFF & idempotency (in explicit test-only unlocked mode), garbage/wrong-key/duplicate `commandId` never toggles relay.
  - `E2E` (6/6 passed): Full Telegram → Gateway → Encrypted LoRa → Pole → GPIO26 → Authenticated ACK → Telegram edit pipeline for `LIGHT ON` and `LIGHT OFF` (truthfully reporting `NOT VERIFIED` without load feedback), production safety lock E2E block reporting, Pole disconnected / `ACK_TIMEOUT` reporting `UNKNOWN` (no fake success), lost first RF packet recovery on retry without double actuation, tampered ACK rejection, and Gateway/Pole restart epoch/replay safety.

## 3. Real-Hardware Verification Status

- `pio device list` reported **0 attached serial devices** on the host machine during this session.
- **Hardware tests pending**:
  1. Provision `config/secrets.h` using `python tools/generate_keys.py`, real Wi-Fi/setup portal credentials, Telegram Bot Token, and admin user IDs.
  2. Flash `gateway_esp32s3` and `pole_esp32` over USB/UART.
  3. Verify ESP32-S3 OPI PSRAM & 16 MB Flash detection and SX1278 SPI chip initialization on both boards via Serial monitor.
  4. Verify live Wi-Fi connection, NTP time sync, TLS-verified Telegram `getMe` / `getUpdates`, and Wi-Fi replacement/rollback on Gateway.
  5. Verify 433.920 MHz SF11 LoRa range/RSSI/SNR and authenticated ACK between Gateway and Pole with matched antennas attached.
  6. Verify `GPIO26` Active-LOW behavior on an isolated low-voltage bench setup (`MSCB_BENCH_RELAY_UNLOCK=1` only on isolated LVDC bench, never mains) and confirm `MSCB_RELAYS_LOCKED_DISABLED=1` blocks actuation in production builds.
