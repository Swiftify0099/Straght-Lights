#include "pole_app.h"
#include <Arduino.h>
#include <SPI.h>
#include "config/build_config.h"
#include "config/board_pins.h"
#include "protocol/lora_radio.h"
#include "protocol/sx1278_radio.h"
#include "security/mbedtls_crypto_backend.h"
#include "security/secure_channel.h"
#include "storage/pole_storage.h"
#include "relay/relay_driver.h"
#include "feedback/feedback_interface.h"
#include "lora/pole_command_processor.h"
#include "diagnostics/pole_diagnostics.h"

#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #include "secrets.example.h"
#endif

namespace {

SPIClass gPoleSpi(VSPI);
mscb::pole::Esp32GpioHal gGpioHal;
mscb::pole::RelayDriver gRelay(gGpioHal);
mscb::pole::UnconfiguredFeedbackProvider gFeedback;
mscb::pole::NvsPoleStorage gStorage;
mscb::security::MbedTlsCryptoBackend gCrypto;
mscb::security::SecureChannel gChannel(gCrypto);
mscb::protocol::Sx1278RadioDriver gRadio(
    gPoleSpi,
    mscb::pins::PolePins::loraSck,
    mscb::pins::PolePins::loraMiso,
    mscb::pins::PolePins::loraMosi,
    mscb::pins::PolePins::loraNss,
    mscb::pins::PolePins::loraRst,
    mscb::pins::PolePins::loraDio0);

mscb::pole::PoleCommandProcessor* gProcessor = nullptr;
bool gSubsystemsReady = false;
uint32_t gLastStatusLedMs = 0;
bool gLedState = false;

} // namespace

namespace mscb {
namespace pole {

void appSetup() {
    // 1. Apply GPIO26 OFF (HIGH) immediately as the first action after reset
    gRelay.initSafeOff();

    pinMode(mscb::pins::PolePins::statusLed, OUTPUT);
    digitalWrite(mscb::pins::PolePins::statusLed, LOW);

    Serial.begin(MSCB_SERIAL_BAUD_RATE);
    delay(200);

    if (!gStorage.begin()) {
        Serial.println("[POLE] CRITICAL: NVS init failed; staying fail-safe OFF");
        return;
    }

    uint32_t bootEpoch = 0;
    if (!gStorage.incrementAndGetBootEpoch(bootEpoch)) {
        Serial.println("[POLE] CRITICAL: Failed to advance monotonic boot epoch; LoRa TX disabled");
        return;
    }

    uint32_t peerMinEpoch = 0;
    gStorage.getPeerMinEpoch(MSCB_GATEWAY_NODE_ID, peerMinEpoch);

    logPoleBootBanner(MSCB_POLE_NODE_ID, bootEpoch, gRelay.isSafetyLocked());

    if (!gChannel.init(MSCB_LORA_MASTER_KEY, MSCB_INSTALLATION_SALT,
                       MSCB_POLE_NODE_ID, MSCB_GATEWAY_NODE_ID,
                       bootEpoch, peerMinEpoch)) {
        Serial.println("[POLE] CRITICAL: Master key not provisioned or invalid (all-zero rejected); LoRa disabled");
        return;
    }

    mscb::protocol::LoraRadioConfig radioCfg{};
    radioCfg.freqHz = MSCB_LORA_FREQ_HZ;
    radioCfg.bandwidthHz = MSCB_LORA_BANDWIDTH_HZ;
    radioCfg.spreadingFactor = MSCB_LORA_SPREADING_FACTOR;
    radioCfg.codingRate = MSCB_LORA_CODING_RATE;
    radioCfg.syncWord = MSCB_LORA_SYNC_WORD;
    radioCfg.preambleLen = MSCB_LORA_PREAMBLE_LEN;
    radioCfg.txPowerDbm = MSCB_LORA_TX_POWER_DBM;
    radioCfg.crcEnabled = MSCB_LORA_CRC_ENABLED;

    if (!gRadio.begin(radioCfg)) {
        Serial.printf("[POLE] ERROR: SX1278 LoRa init failed (status=%d)\n", gRadio.lastDriverStatus());
        return;
    }

    static PoleCommandProcessor processor(
        MSCB_POLE_NODE_ID,
        MSCB_GATEWAY_NODE_ID,
        gRadio,
        gChannel,
        gRelay,
        gFeedback,
        gStorage);
    gProcessor = &processor;
    gSubsystemsReady = true;
    Serial.println("[POLE] Ready and listening for authenticated Gateway commands.");
}

void appLoop() {
    if (gSubsystemsReady && gProcessor) {
        gProcessor->pollAndProcess();
    }

    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - gLastStatusLedMs) >= 1000UL) {
        gLastStatusLedMs = now;
        gLedState = !gLedState;
        digitalWrite(mscb::pins::PolePins::statusLed, gLedState ? HIGH : LOW);
    }
}

} // namespace pole
} // namespace mscb
