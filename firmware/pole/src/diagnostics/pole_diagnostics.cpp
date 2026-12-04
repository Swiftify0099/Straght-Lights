#include "pole_diagnostics.h"

#if defined(ARDUINO)
#include <Arduino.h>
#include "config/build_config.h"
#include "config/board_pins.h"
#endif

namespace mscb {
namespace pole {

void logPoleBootBanner(uint16_t poleNodeId, uint32_t bootEpoch, bool relaysLocked) {
#if defined(ARDUINO)
    Serial.printf("[POLE] MSCB Smart Pole Phase 1 (%s)\n", MSCB_PHASE1_VERSION_STR);
    Serial.printf("[POLE] NodeId=0x%04X BootEpoch=%lu RelayPin=GPIO%d ActiveLow=%s SafetyLock=%s\n",
                  static_cast<unsigned>(poleNodeId),
                  static_cast<unsigned long>(bootEpoch),
                  static_cast<int>(pins::PolePins::relay),
                  pins::PolePins::relayActiveLow ? "YES" : "NO",
                  relaysLocked ? "LOCKED_DISABLED" : "BENCH_UNLOCKED");
    Serial.printf("[POLE] LoRa SX1278: freq=%lu Hz SF=%u BW=%lu Hz CR=4/%u Sync=0x%02X TxPow=%d dBm\n",
                  static_cast<unsigned long>(MSCB_LORA_FREQ_HZ),
                  static_cast<unsigned>(MSCB_LORA_SPREADING_FACTOR),
                  static_cast<unsigned long>(MSCB_LORA_BANDWIDTH_HZ),
                  static_cast<unsigned>(MSCB_LORA_CODING_RATE),
                  static_cast<unsigned>(MSCB_LORA_SYNC_WORD),
                  static_cast<int>(MSCB_LORA_TX_POWER_DBM));
#endif
}

} // namespace pole
} // namespace mscb
