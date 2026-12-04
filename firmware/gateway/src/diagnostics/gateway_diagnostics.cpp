#include "gateway_diagnostics.h"

#if defined(ARDUINO)
#include <Arduino.h>
#include "config/build_config.h"
#include "config/board_pins.h"
#endif

namespace mscb {
namespace gateway {

namespace {
DiagnosticsSink gDiagSink = nullptr;
void* gDiagSinkCtx = nullptr;
} // namespace

void setDiagnosticsSink(DiagnosticsSink sink, void* ctx) {
    gDiagSink = sink;
    gDiagSinkCtx = ctx;
}

void logGatewayEvent(const char* tag, const char* event, const char* detail) {
    if (!tag || !event) {
        return;
    }
    if (gDiagSink) {
        gDiagSink(tag, event, detail, gDiagSinkCtx);
    }
#if defined(ARDUINO)
    if (detail && detail[0] != '\0') {
        Serial.printf("[%s] %s (%s)\n", tag, event, detail);
    } else {
        Serial.printf("[%s] %s\n", tag, event);
    }
#else
    (void)detail;
#endif
}

void logGatewayBootBanner(uint16_t gatewayNodeId, uint32_t bootEpoch, bool psramReady) {
#if defined(ARDUINO)
    Serial.printf("[GW] MSCB Smart Pole Gateway Phase 1 (%s)\n", MSCB_PHASE1_VERSION_STR);
    Serial.printf("[GW] NodeId=0x%04X BootEpoch=%lu Flash=%uMB PSRAM=%s (%lu KB)\n",
                  static_cast<unsigned>(gatewayNodeId),
                  static_cast<unsigned long>(bootEpoch),
                  static_cast<unsigned>(ESP.getFlashChipSize() / (1024UL * 1024UL)),
                  psramReady ? "OK" : "NONE",
                  static_cast<unsigned long>(ESP.getPsramSize() / 1024UL));
    Serial.printf("[GW] LoRa SX1278 FSPI: SCK=%d MISO=%d MOSI=%d NSS=%d RST=%d DIO0=%d\n",
                  pins::GatewayPins::loraSck,
                  pins::GatewayPins::loraMiso,
                  pins::GatewayPins::loraMosi,
                  pins::GatewayPins::loraNss,
                  pins::GatewayPins::loraRst,
                  pins::GatewayPins::loraDio0);
    Serial.printf("[GW] LoRa RF: freq=%lu Hz SF=%u BW=%lu Hz CR=4/%u Sync=0x%02X TxPow=%d dBm\n",
                  static_cast<unsigned long>(MSCB_LORA_FREQ_HZ),
                  static_cast<unsigned>(MSCB_LORA_SPREADING_FACTOR),
                  static_cast<unsigned long>(MSCB_LORA_BANDWIDTH_HZ),
                  static_cast<unsigned>(MSCB_LORA_CODING_RATE),
                  static_cast<unsigned>(MSCB_LORA_SYNC_WORD),
                  static_cast<int>(MSCB_LORA_TX_POWER_DBM));
#endif
}

} // namespace gateway
} // namespace mscb
