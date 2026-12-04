#pragma once
/**
 * @file hardware_config.example.h
 * @brief Example hardware & RF configuration template for MSCB Smart Pole Phase 1.
 *
 * Authoritative pin mappings are enforced in `shared/config/board_pins.h`.
 * Copy or override non-secret installation parameters as needed.
 */

// ---------------------------------------------------------------------------
// Device Identities (Phase 1: 1 Gateway + 1 Pole)
// ---------------------------------------------------------------------------
#define MSCB_GATEWAY_ID_STR         "GW-001"
#define MSCB_GATEWAY_NODE_ID        0x0001U

#define MSCB_POLE_ID_STR            "POLE-001"
#define MSCB_POLE_NODE_ID           0x0002U

// ---------------------------------------------------------------------------
// LoRa Radio Configuration (SX1278 @ 433 MHz)
// Confirm regional RF authorization & antenna matching before transmitting.
// ---------------------------------------------------------------------------
#define MSCB_LORA_FREQ_HZ           433920000UL  // 433.920 MHz
#define MSCB_LORA_BANDWIDTH_HZ      125000UL     // 125 kHz
#define MSCB_LORA_SPREADING_FACTOR  11           // Phase 1 required default: SF11
#define MSCB_LORA_CODING_RATE       5            // CR 4/5
#define MSCB_LORA_PREAMBLE_LEN      8            // 8 symbols
#define MSCB_LORA_SYNC_WORD         0x12         // Network-specific sync word
#define MSCB_LORA_CRC_ENABLED       true         // Hardware CRC enabled
#define MSCB_LORA_TX_POWER_DBM      8            // +8 dBm conducted (respects WPC 10mW ERP ceiling)

// ---------------------------------------------------------------------------
// Relay Safety Configuration (Pole Only)
// Production safety lock MUST remain 1 unless building a dedicated
// isolated low-voltage bench-test profile with explicit authorization.
// ---------------------------------------------------------------------------
// #define MSCB_RELAYS_LOCKED_DISABLED 1
