#pragma once
/**
 * @file sx1278_radio.h
 * @brief Concrete RadioLib SX1278 SPI driver for ESP32-S3 Gateway and ESP32 Pole.
 */

#include "protocol/lora_radio.h"

#if defined(ARDUINO)
#include <SPI.h>
#include <RadioLib.h>

namespace mscb {
namespace protocol {

class Sx1278RadioDriver final : public ILoraRadio {
public:
    Sx1278RadioDriver(SPIClass& spi, int8_t sck, int8_t miso, int8_t mosi,
                      int8_t nss, int8_t rst, int8_t dio0);

    bool begin(const LoraRadioConfig& cfg) override;
    bool transmit(const uint8_t* data, size_t len) override;
    bool pollReceive(LoraRxPacket& outPkt) override;
    bool isInitialized() const override { return initialized_; }

    int16_t lastDriverStatus() const { return lastStatus_; }

private:
    static void IRAM_ATTR onDio0Rise();
    static volatile bool rxFlag_;

    SPIClass& spi_;
    int8_t sck_;
    int8_t miso_;
    int8_t mosi_;
    int8_t nss_;
    int8_t rst_;
    int8_t dio0_;

    Module* module_ = nullptr;
    SX1278* radio_ = nullptr;
    bool initialized_ = false;
    int16_t lastStatus_ = 0;
};

} // namespace protocol
} // namespace mscb
#endif
