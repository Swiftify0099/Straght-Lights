# Hardware Pin Mapping — MSCB Smart Pole Phase 1

All pin mappings are centralized in `shared/config/board_pins.h` with compile-time `static_assert` conflict checks and verified against the hardware documentation (`MSCB-DOC-03` / `GwBoardPins.h` / `PoleBoardPins.h`).

## 1. Main Gateway — ESP32-S3-WROOM-1 N16R8

- **Board**: `ESP32-S3-WROOM` (`N16R8`: 16 MB QIO Flash, 8 MB OPI PSRAM)
- **PlatformIO Board ID**: `freenove_esp32_s3_wroom` with `16MB` flash override and `default_16MB.csv` partitions

| Signal | GPIO | Bus / Peripheral | Notes |
|---|---:|---|---|
| `LORA_SCK` | 12 | FSPI (SPI2) CLK | Native IOMUX |
| `LORA_MISO` | 13 | FSPI (SPI2) MISO | Native IOMUX |
| `LORA_MOSI` | 11 | FSPI (SPI2) MOSI | Native IOMUX |
| `LORA_NSS` | 10 | FSPI (SPI2) CS0 | Active LOW |
| `LORA_RST` | 14 | General GPIO | Active LOW reset |
| `LORA_DIO0` | 2 | External IRQ | SX1278 RX/TX done |
| `STATUS_LED` | 21 | General GPIO | Gateway heartbeat LED |

**Forbidden ESP32-S3 N16R8 Pins (Enforced via `static_assert`)**:
- `GPIO 26–37`: Internally bonded to Octal SPI Flash / 8 MB OPI PSRAM.
- `GPIO 19–20`: Native USB D-/D+.
- `GPIO 43–44`: UART0 TX/RX.
- `GPIO 0, 45, 46`: Boot / voltage strapping pins.

## 2. Field Pole — ESP32-WROOM-32 DevKit

- **Board**: `ESP32-WROOM` (`esp32dev`, 4 MB Flash, no PSRAM)

| Signal | GPIO | Bus / Peripheral | Notes |
|---|---:|---|---|
| `LORA_SCK` | 18 | VSPI (SPI3) CLK | Standard VSPI |
| `LORA_MISO` | 19 | VSPI (SPI3) MISO | Standard VSPI |
| `LORA_MOSI` | 23 | VSPI (SPI3) MOSI | Standard VSPI |
| `LORA_NSS` | 5 | VSPI (SPI3) CS0 | Requires 10 kΩ pull-up to 3.3 V |
| `LORA_RST` | 14 | General GPIO | Active LOW reset |
| `LORA_DIO0` | 4 | External IRQ | Safe non-strapping IRQ |
| `RELAY_PIN` | 26 | Digital Output | **Active LOW**: `LOW` = ON, `HIGH` = OFF |
| `STATUS_LED` | 2 | Digital Output | Onboard diagnostic LED |
| Load Feedback | None | — | **Not configured in Phase 1** (`-1`) |

**Forbidden ESP32-WROOM Pins (Enforced via `static_assert`)**:
- `GPIO 6–11`: Internal SPI Flash bus.
- `GPIO 0, 12 (MTDI), 15 (MTDO)`: Boot/strapping pins.
- `GPIO 1, 3`: UART0 TX/RX.

## 3. SX1278 LoRa Radio Settings (Both Boards)

- **Frequency**: `433.920 MHz` (`433920000 Hz`, verify regional RF authorization & 433 MHz antenna before RF TX)
- **Spreading Factor**: `SF11` (Phase 1 mandatory default)
- **Bandwidth**: `125 kHz`
- **Coding Rate**: `4/5`
- **Preamble Length**: `8` symbols
- **Hardware CRC**: Enabled
- **Sync Word**: `0x12`
- **Conducted TX Power**: `+8 dBm` (respects WPC 10 mW ERP ceiling with standard whip antenna)
