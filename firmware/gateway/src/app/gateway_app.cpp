#include "gateway_app.h"
#include <Arduino.h>
#include <SPI.h>
#include <time.h>
#include "config/build_config.h"
#include "config/board_pins.h"
#include "protocol/sx1278_radio.h"
#include "security/mbedtls_crypto_backend.h"
#include "security/secure_channel.h"
#include "storage/gateway_storage.h"
#include "wifi/wifi_manager.h"
#include "wifi/esp32_wifi_hal.h"
#include "lora/gateway_lora_manager.h"
#include "telegram/telegram_bot.h"
#include "telegram/esp32_telegram_transport.h"
#include "diagnostics/gateway_diagnostics.h"

#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #include "secrets.example.h"
#endif

namespace {

SPIClass gGwSpi(FSPI);
mscb::gateway::NvsGatewayStorage gStorage;
mscb::gateway::Esp32WifiHal gWifiHal(gStorage, MSCB_SETUP_PORTAL_PIN);
mscb::gateway::WifiManager gWifi(gWifiHal, gStorage);

mscb::security::MbedTlsCryptoBackend gCrypto;
mscb::security::SecureChannel gChannel(gCrypto);
mscb::protocol::Sx1278RadioDriver gRadio(
    gGwSpi,
    mscb::pins::GatewayPins::loraSck,
    mscb::pins::GatewayPins::loraMiso,
    mscb::pins::GatewayPins::loraMosi,
    mscb::pins::GatewayPins::loraNss,
    mscb::pins::GatewayPins::loraRst,
    mscb::pins::GatewayPins::loraDio0);

mscb::gateway::GatewayLoraManager gLora(
    MSCB_GATEWAY_NODE_ID,
    MSCB_POLE_NODE_ID,
    gRadio,
    gChannel,
    gStorage);

mscb::gateway::Esp32TelegramTransport gTgTransport(MSCB_TELEGRAM_BOT_TOKEN);
mscb::gateway::TelegramBot gBot(
    gTgTransport,
    gWifi,
    gLora,
    MSCB_TELEGRAM_ADMIN_IDS,
    MSCB_TELEGRAM_ADMIN_COUNT,
    &gStorage);

bool gLoraReady = false;
bool gCryptoReady = false;
uint32_t gLastLedMs = 0;
bool gLedState = false;

} // namespace

namespace mscb {
namespace gateway {

void appSetup() {
    pinMode(mscb::pins::GatewayPins::statusLed, OUTPUT);
    digitalWrite(mscb::pins::GatewayPins::statusLed, LOW);

    Serial.begin(MSCB_SERIAL_BAUD_RATE);
    delay(200);

    if (!gStorage.begin()) {
        Serial.println("[GW] CRITICAL: NVS initialization failed.");
        return;
    }

    uint32_t bootEpoch = 0;
    if (!gStorage.incrementAndGetBootEpoch(bootEpoch)) {
        Serial.println("[GW] CRITICAL: Monotonic boot epoch advance failed; LoRa TX disabled.");
    } else {
        uint32_t peerMinEpoch = 0;
        gStorage.getPeerMinEpoch(MSCB_POLE_NODE_ID, peerMinEpoch);
        gCryptoReady = gChannel.init(
            MSCB_LORA_MASTER_KEY,
            MSCB_INSTALLATION_SALT,
            MSCB_GATEWAY_NODE_ID,
            MSCB_POLE_NODE_ID,
            bootEpoch,
            peerMinEpoch);
    }

    logGatewayBootBanner(MSCB_GATEWAY_NODE_ID, bootEpoch, psramFound());

    if (!gCryptoReady) {
        Serial.println("[GW] WARNING: LoRa master key unprovisioned or invalid; LoRa TX/RX disabled.");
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

    gLoraReady = gRadio.begin(radioCfg);
    if (!gLoraReady) {
        Serial.printf("[GW] ERROR: SX1278 LoRa init failed (status=%d)\n", gRadio.lastDriverStatus());
    }

    gBot.setHardwareReadyFlags(gLoraReady, gCryptoReady);
    gBot.begin();
    gWifi.begin(millis(),
                MSCB_DEFAULT_WIFI_SSID,
                MSCB_DEFAULT_WIFI_PASS,
                MSCB_SETUP_AP_SSID,
                MSCB_SETUP_AP_PASS);
}

void appLoop() {
    const uint32_t nowMs = millis();

    // 1. Non-blocking Wi-Fi state machine + protected setup portal
    gWifi.update(nowMs);
    if (gWifi.isSetupPortalActive()) {
        WifiCredentials submitted;
        if (gWifiHal.handlePortalTick(submitted)) {
            char err[64];
            gWifi.beginPendingReplacement(submitted.ssid, submitted.password, nowMs, err, sizeof(err));
            submitted.wipe();
        }
    }

    if (gWifi.isConnected()) {
        gWifiHal.ensureNtpStarted();
    }

    const time_t nowSec = time(nullptr);
    const uint32_t utcSec = (nowSec >= 1704067200L) ? static_cast<uint32_t>(nowSec) : 0U;
    const bool timeValid = gWifiHal.isSystemTimeValid();

    // 2. Non-blocking LoRa command/ACK loop
    CompletedLoraResult completed{};
    if (gLora.update(nowMs, utcSec, completed)) {
        gBot.onLoraCommandCompleted(completed, nowMs, utcSec);
    }

    // 3. Non-blocking Telegram API verification and polling
    gBot.update(nowMs, utcSec, timeValid);

    // 4. Heartbeat LED (slow when Wi-Fi & Telegram online, fast when offline/verifying)
    const uint32_t blinkPeriod = (gWifi.isConnected() && gBot.isOnline()) ? 1000UL : 250UL;
    if (static_cast<uint32_t>(nowMs - gLastLedMs) >= blinkPeriod) {
        gLastLedMs = nowMs;
        gLedState = !gLedState;
        digitalWrite(mscb::pins::GatewayPins::statusLed, gLedState ? HIGH : LOW);
    }
}

} // namespace gateway
} // namespace mscb
