#pragma once
/**
 * @file build_config.h
 * @brief Central Phase 1 build, RF, timing, and safety configuration.
 */

#include <stdint.h>
#include <stdbool.h>

#if defined(__has_include)
  #if __has_include("hardware_config.h")
    #include "hardware_config.h"
  #endif
#endif

// Firmware identification
#define MSCB_PHASE1_VERSION_STR     "1.0.0-phase1"
#define MSCB_PROTOCOL_VERSION       1U

// Device ID defaults
#ifndef MSCB_GATEWAY_ID_STR
  #define MSCB_GATEWAY_ID_STR       "GW-001"
#endif
#ifndef MSCB_GATEWAY_NODE_ID
  #define MSCB_GATEWAY_NODE_ID      0x0001U
#endif
#ifndef MSCB_POLE_ID_STR
  #define MSCB_POLE_ID_STR          "POLE-001"
#endif
#ifndef MSCB_POLE_NODE_ID
  #define MSCB_POLE_NODE_ID         0x0002U
#endif

// LoRa RF defaults (Phase 1: SX1278, SF11, BW 125 kHz, CR 4/5, Preamble 8, CRC ON)
#ifndef MSCB_LORA_FREQ_HZ
  #define MSCB_LORA_FREQ_HZ         433920000UL
#endif
#ifndef MSCB_LORA_BANDWIDTH_HZ
  #define MSCB_LORA_BANDWIDTH_HZ    125000UL
#endif
#ifndef MSCB_LORA_SPREADING_FACTOR
  #define MSCB_LORA_SPREADING_FACTOR 11U
#endif
#ifndef MSCB_LORA_CODING_RATE
  #define MSCB_LORA_CODING_RATE     5U
#endif
#ifndef MSCB_LORA_PREAMBLE_LEN
  #define MSCB_LORA_PREAMBLE_LEN    8U
#endif
#ifndef MSCB_LORA_SYNC_WORD
  #define MSCB_LORA_SYNC_WORD       0x12U
#endif
#ifndef MSCB_LORA_CRC_ENABLED
  #define MSCB_LORA_CRC_ENABLED     true
#endif
#ifndef MSCB_LORA_TX_POWER_DBM
  #define MSCB_LORA_TX_POWER_DBM    8
#endif

// Enforce Phase 1 LoRa parameter sanity at compile time
static_assert(MSCB_LORA_SPREADING_FACTOR == 11U, "Phase 1 requires SF11 default spreading factor.");
static_assert(MSCB_LORA_BANDWIDTH_HZ == 125000UL, "Phase 1 requires 125 kHz bandwidth.");
static_assert(MSCB_LORA_CODING_RATE == 5U, "Phase 1 requires CR 4/5.");
static_assert(MSCB_LORA_PREAMBLE_LEN == 8U, "Phase 1 requires 8-symbol preamble.");
static_assert(MSCB_LORA_TX_POWER_DBM >= 2 && MSCB_LORA_TX_POWER_DBM <= 17,
              "TX power out of safe/legal SX1278 Phase 1 bounds.");

// LoRa reliability timings (SF11 ~ 600-800ms airtime per packet)
#ifndef MSCB_LORA_ACK_TIMEOUT_MS
  #define MSCB_LORA_ACK_TIMEOUT_MS  4500UL
#endif
#ifndef MSCB_LORA_MAX_RETRIES
  #define MSCB_LORA_MAX_RETRIES     2U
#endif
#ifndef MSCB_LORA_POLE_OFFLINE_MS
  #define MSCB_LORA_POLE_OFFLINE_MS 90000UL
#endif

// Wi-Fi & Telegram timings
#ifndef MSCB_WIFI_CONNECT_TIMEOUT_MS
  #define MSCB_WIFI_CONNECT_TIMEOUT_MS    20000UL
#endif
#ifndef MSCB_WIFI_RECONNECT_INTERVAL_MS
  #define MSCB_WIFI_RECONNECT_INTERVAL_MS 15000UL
#endif
#ifndef MSCB_WIFI_VERIFY_TIMEOUT_MS
  #define MSCB_WIFI_VERIFY_TIMEOUT_MS     25000UL
#endif
#ifndef MSCB_TG_POLL_INTERVAL_MS
  #define MSCB_TG_POLL_INTERVAL_MS        1500UL
#endif
#ifndef MSCB_TG_HTTP_TIMEOUT_MS
  #define MSCB_TG_HTTP_TIMEOUT_MS         8000UL
#endif
#ifndef MSCB_TG_MAX_RETRIES
  #define MSCB_TG_MAX_RETRIES             3U
#endif
#ifndef MSCB_GW_ONLINE_STABILITY_MS
  #define MSCB_GW_ONLINE_STABILITY_MS     2000UL
#endif

// Production relay safety lock: NEVER silently remove or weaken!
// Only an explicit bench LVDC profile (`MSCB_BENCH_RELAY_UNLOCK == 1`) may unlock.
#if defined(MSCB_BENCH_RELAY_UNLOCK) && (MSCB_BENCH_RELAY_UNLOCK == 1)
  #ifndef MSCB_RELAYS_LOCKED_DISABLED
    #define MSCB_RELAYS_LOCKED_DISABLED 0
  #endif
#endif

#ifndef MSCB_RELAYS_LOCKED_DISABLED
  #define MSCB_RELAYS_LOCKED_DISABLED 1
#endif

#define MSCB_SERIAL_BAUD_RATE       115200UL
