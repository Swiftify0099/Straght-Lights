# Relay Operation, Safety Lock & Honest Feedback — Phase 1

## 1. GPIO26 Active-LOW Mapping

- **Target Board**: Field Pole (`ESP32-WROOM-32`), `GPIO26`.
- **Logic**: Active LOW:
  - `GPIO26 = LOW (0)` → Relay ON command
  - `GPIO26 = HIGH (1)` → Relay OFF command
- **Startup Safety**: `RelayDriver::initSafeOff()` writes `HIGH` (OFF) immediately as the first action in `setup()` before configuring `OUTPUT` and re-asserts `HIGH` after `pinMode`.
- **No Toggle**: Only explicit `LIGHT_ON` and `LIGHT_OFF` commands are supported; both are idempotent.

## 2. Production Relay Safety Lock (`MSCB_RELAYS_LOCKED_DISABLED`)

- `MSCB_RELAYS_LOCKED_DISABLED=1` is enabled by default in `platformio.ini` (`pole_esp32`) and `shared/config/build_config.h`.
- While locked, `RelayDriver::turnOn()` refuses to energize `GPIO26`, keeps `GPIO26 = HIGH (OFF)`, and returns `ExecResult::kBlockedBySafetyLock` (`ErrorCode::kSafetyLocked`).
- The Pole transmits an authenticated ACK truthfully reporting `COMMAND_FAILED` due to `MSCB_RELAYS_LOCKED_DISABLED=1`.
- Unlocking for isolated low-voltage bench commissioning requires an explicit authorized build flag (`-DMSCB_BENCH_RELAY_UNLOCK=1`). **Never perform mains testing without certified electrical isolation and explicit authorization.**

## 3. Authenticated ACK Protocol & Feedback Separation

Every Pole ACK (`AckPayload`, 24 bytes encrypted in AES-256-GCM) reports:
- `poleId`, `commandId`, `originalCmd`, `authResult`, `execResult`
- `gpioOutputState` (`OFF_HIGH` / `ON_LOW`) and `gpioReadbackState` (`HIGH_OFF` / `LOW_ON` / `MISMATCH`)
- `feedbackState` (`NOT_CONFIGURED` in Phase 1)
- `errorCode`, `statusFlags` (`COMMAND_RECEIVED`, `COMMAND_AUTHENTICATED`, `GPIO_OUTPUT_APPLIED`, `RELAY_CONTACT_CONFIRMED`, `LOAD_CURRENT_CONFIRMED`), `poleBootEpoch`, `poleSeqNum`

### Truthful Light State Reporting

GPIO26 readback only confirms the MCU pin state—it does **not** verify relay contact closure or lamp illumination. In Phase 1, `UnconfiguredFeedbackProvider` reports `NOT CONFIGURED`, so Gateway reports:

> `Pole ACK received. GPIO26 ON output applied. Actual lamp/load state is NOT VERIFIED because feedback hardware is not configured.`

On ACK timeout, Gateway reports:

> `⚠️ Pole did not acknowledge the command. Actual relay/load state is UNKNOWN.`
