# Architecture — MSCB Smart Pole Phase 1

## 1. Design Principles

- **Fresh Modular Implementation**: Clean separation between application logic, transport/HAL interfaces, shared wire protocol, and cryptographic engine.
- **Non-Blocking Execution**: Both Gateway and Pole use non-blocking state machines (`WifiManager`, `TelegramBot`, `GatewayLoraManager`, `PoleCommandProcessor`).
- **Single Source of Truth**: Wire protocol (`shared/protocol/`), security (`shared/security/`), RF defaults (`shared/config/build_config.h`), and pin assignments (`shared/config/board_pins.h`) are shared across Gateway, Pole, and tests.
- **Zero Fake Telemetry / Zero Fake ACKs**: Every Telegram state transition corresponds to an actual verified event (`COMMAND_QUEUED` → `LORA_TRANSMITTED` → `POLE_ACK_RECEIVED` / `GPIO_OUTPUT_APPLIED` or `ACK_TIMEOUT` / `COMMAND_FAILED`).

## 2. End-to-End Command & Acknowledgement Path

```text
Telegram Inline Button (Admin Private Chat)
   │
   ▼
Gateway TelegramBot (Allowlist Auth + Callback Validation + Prompt answerCallbackQuery)
   │
   ▼
GatewayLoraManager (Unique commandId, Nonce-protected AES-256-GCM Frame, SF11 TX)
   │
   ▼  [433.920 MHz SX1278 LoRa, BW 125 kHz, CR 4/5, CRC ON]
   │
PoleCommandProcessor (AEAD Tag Auth + Anti-Replay Epoch/Seq + Duplicate Cache)
   │
   ▼
RelayDriver (MSCB_RELAYS_LOCKED_DISABLED Check + Active-LOW GPIO26 + Readback)
   │
   ▼
ILoadFeedbackProvider (Phase 1: UnconfiguredFeedbackProvider -> NOT CONFIGURED)
   │
   ▼
Pole Authenticated ACK (AES-256-GCM Encrypted + Pole Epoch/Seq + Status Flags)
   │
   ▼  [433.920 MHz SX1278 LoRa]
   │
GatewayLoraManager (AEAD Verify + Pole ID & commandId Match + Link Diagnostics)
   │
   ▼
Gateway TelegramBot (editMessageText with Truthful Result & Feedback Status)
```

## 3. Distinct Response States

- `REQUEST_RECEIVED`
- `REQUEST_AUTHORIZED`
- `COMMAND_QUEUED`
- `LORA_TRANSMITTED`
- `POLE_ACK_RECEIVED`
- `GPIO_OUTPUT_APPLIED`
- `LOAD_CONFIRMED` (used only when independent contact & load feedback hardware confirms)
- `COMMAND_FAILED`
- `ACK_TIMEOUT`
- `STATE_UNKNOWN`
