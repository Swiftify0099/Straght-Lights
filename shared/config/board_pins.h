#pragma once
/**
 * @file board_pins.h
 * @brief Single source of truth for verified Gateway (ESP32-S3-WROOM N16R8)
 *        and Field Pole (ESP32-WROOM) hardware pin mappings.
 *
 * Pin mappings verified from hardware documentation (MSCB-DOC-03 / GwBoardPins.h / PoleBoardPins.h).
 * Independent lamp/load feedback hardware is NOT configured in Phase 1 (no pin invented).
 */

#include <stdint.h>

// ===========================================================================
// GATEWAY: ESP32-S3-WROOM-1 N16R8 (16 MB Flash, 8 MB Octal PSRAM)
// Forbidden pins: GPIO 26-37 (Octal Flash/PSRAM), 19-20 (Native USB),
//                 43-44 (UART0), 0/45/46 (Strapping).
// ===========================================================================
namespace mscb {
namespace pins {

struct GatewayPins {
    static constexpr int8_t loraSck   = 12;  // FSPI CLK
    static constexpr int8_t loraMiso  = 13;  // FSPI MISO
    static constexpr int8_t loraMosi  = 11;  // FSPI MOSI
    static constexpr int8_t loraNss   = 10;  // FSPI CS0 (Active LOW)
    static constexpr int8_t loraRst   = 14;  // SX1278 Reset (Active LOW)
    static constexpr int8_t loraDio0  = 2;   // SX1278 DIO0 IRQ
    static constexpr int8_t statusLed = 21;  // Diagnostic heartbeat LED
};

// ===========================================================================
// POLE: ESP32-WROOM-32 DevKit (4 MB Flash, No PSRAM)
// Forbidden pins: GPIO 6-11 (SPI Flash), 12 (MTDI), 15 (MTDO), 1/3 (UART0).
// ===========================================================================
struct PolePins {
    static constexpr int8_t loraSck   = 18;  // VSPI CLK
    static constexpr int8_t loraMiso  = 19;  // VSPI MISO
    static constexpr int8_t loraMosi  = 23;  // VSPI MOSI
    static constexpr int8_t loraNss   = 5;   // VSPI CS0 (10k pull-up to 3.3V)
    static constexpr int8_t loraRst   = 14;  // SX1278 Reset (Active LOW)
    static constexpr int8_t loraDio0  = 4;   // SX1278 DIO0 IRQ

    // Relay output (Active LOW: LOW = ON, HIGH = OFF)
    static constexpr int8_t relay     = 26;  // GPIO26
    static constexpr bool   relayActiveLow = true;
    static constexpr uint8_t relayOnLevel  = 0;  // LOW
    static constexpr uint8_t relayOffLevel = 1;  // HIGH

    static constexpr int8_t statusLed = 2;   // Onboard diagnostic LED

    // Independent load/lamp feedback hardware is NOT configured in Phase 1.
    static constexpr int8_t feedbackSensorPin = -1;
};

constexpr bool isEsp32S3ForbiddenOctalPin(int8_t p) { return p >= 26 && p <= 37; }
constexpr bool isEsp32S3UsbPin(int8_t p)            { return p == 19 || p == 20; }
constexpr bool isEsp32S3Uart0Pin(int8_t p)          { return p == 43 || p == 44; }
constexpr bool isEsp32S3StrappingPin(int8_t p)      { return p == 0 || p == 45 || p == 46; }

constexpr bool isEsp32ForbiddenFlashPin(int8_t p)   { return p >= 6 && p <= 11; }
constexpr bool isEsp32ForbiddenStrapPin(int8_t p)   { return p == 12 || p == 15 || p == 0; }
constexpr bool isEsp32Uart0Pin(int8_t p)            { return p == 1 || p == 3; }

// Gateway compile-time safety checks
static_assert(!isEsp32S3ForbiddenOctalPin(GatewayPins::loraSck),  "Gateway SCK collides with Octal Flash/PSRAM");
static_assert(!isEsp32S3ForbiddenOctalPin(GatewayPins::loraMiso), "Gateway MISO collides with Octal Flash/PSRAM");
static_assert(!isEsp32S3ForbiddenOctalPin(GatewayPins::loraMosi), "Gateway MOSI collides with Octal Flash/PSRAM");
static_assert(!isEsp32S3ForbiddenOctalPin(GatewayPins::loraNss),  "Gateway NSS collides with Octal Flash/PSRAM");
static_assert(!isEsp32S3ForbiddenOctalPin(GatewayPins::loraRst),  "Gateway RST collides with Octal Flash/PSRAM");
static_assert(!isEsp32S3ForbiddenOctalPin(GatewayPins::loraDio0), "Gateway DIO0 collides with Octal Flash/PSRAM");
static_assert(!isEsp32S3ForbiddenOctalPin(GatewayPins::statusLed),"Gateway LED collides with Octal Flash/PSRAM");

static_assert(!isEsp32S3UsbPin(GatewayPins::loraSck) && !isEsp32S3UsbPin(GatewayPins::loraMiso) &&
              !isEsp32S3UsbPin(GatewayPins::loraMosi) && !isEsp32S3UsbPin(GatewayPins::loraNss) &&
              !isEsp32S3UsbPin(GatewayPins::loraRst) && !isEsp32S3UsbPin(GatewayPins::loraDio0),
              "Gateway LoRa pin collides with Native USB (19/20)");

static_assert(!isEsp32S3Uart0Pin(GatewayPins::loraSck) && !isEsp32S3Uart0Pin(GatewayPins::loraMiso) &&
              !isEsp32S3Uart0Pin(GatewayPins::loraMosi) && !isEsp32S3Uart0Pin(GatewayPins::loraNss) &&
              !isEsp32S3Uart0Pin(GatewayPins::loraRst) && !isEsp32S3Uart0Pin(GatewayPins::loraDio0),
              "Gateway LoRa pin collides with UART0 (43/44)");

static_assert(!isEsp32S3StrappingPin(GatewayPins::loraSck) && !isEsp32S3StrappingPin(GatewayPins::loraMosi) &&
              !isEsp32S3StrappingPin(GatewayPins::loraNss) && !isEsp32S3StrappingPin(GatewayPins::loraRst),
              "Gateway output collides with strapping pin");

static_assert(GatewayPins::loraSck != GatewayPins::loraMiso &&
              GatewayPins::loraSck != GatewayPins::loraMosi &&
              GatewayPins::loraSck != GatewayPins::loraNss  &&
              GatewayPins::loraSck != GatewayPins::loraRst  &&
              GatewayPins::loraSck != GatewayPins::loraDio0 &&
              GatewayPins::loraMiso != GatewayPins::loraMosi &&
              GatewayPins::loraMiso != GatewayPins::loraNss  &&
              GatewayPins::loraMiso != GatewayPins::loraRst  &&
              GatewayPins::loraMiso != GatewayPins::loraDio0 &&
              GatewayPins::loraMosi != GatewayPins::loraNss  &&
              GatewayPins::loraMosi != GatewayPins::loraRst  &&
              GatewayPins::loraMosi != GatewayPins::loraDio0 &&
              GatewayPins::loraNss  != GatewayPins::loraRst  &&
              GatewayPins::loraNss  != GatewayPins::loraDio0 &&
              GatewayPins::loraRst  != GatewayPins::loraDio0,
              "Gateway LoRa pin collision detected");

// Pole compile-time safety checks
static_assert(PolePins::relay == 26, "Phase 1 requires Relay on GPIO26");
static_assert(PolePins::relayActiveLow, "Phase 1 requires Relay Active LOW");
static_assert(PolePins::feedbackSensorPin == -1, "Phase 1 must not invent feedback pin");

static_assert(!isEsp32ForbiddenFlashPin(PolePins::loraSck) &&
              !isEsp32ForbiddenFlashPin(PolePins::loraMiso) &&
              !isEsp32ForbiddenFlashPin(PolePins::loraMosi) &&
              !isEsp32ForbiddenFlashPin(PolePins::loraNss) &&
              !isEsp32ForbiddenFlashPin(PolePins::loraRst) &&
              !isEsp32ForbiddenFlashPin(PolePins::loraDio0) &&
              !isEsp32ForbiddenFlashPin(PolePins::relay),
              "Pole pin collides with SPI Flash (6-11)");

static_assert(!isEsp32ForbiddenStrapPin(PolePins::relay) &&
              !isEsp32ForbiddenStrapPin(PolePins::loraRst) &&
              !isEsp32ForbiddenStrapPin(PolePins::loraDio0),
              "Pole pin collides with forbidden strapping pin (0/12/15)");

static_assert(!isEsp32Uart0Pin(PolePins::relay) &&
              !isEsp32Uart0Pin(PolePins::loraNss) &&
              !isEsp32Uart0Pin(PolePins::loraRst) &&
              !isEsp32Uart0Pin(PolePins::loraDio0),
              "Pole pin collides with UART0 (1/3)");

} // namespace pins
} // namespace mscb
