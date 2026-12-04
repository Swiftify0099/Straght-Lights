#pragma once
/**
 * @file lora_radio.h
 * @brief Abstract LoRa transceiver interface and RadioLib SX1278 driver adapter.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

namespace mscb {
namespace protocol {

struct LoraRadioConfig {
    uint32_t freqHz = 433920000UL;
    uint32_t bandwidthHz = 125000UL;
    uint8_t  spreadingFactor = 11U;
    uint8_t  codingRate = 5U;
    uint8_t  syncWord = 0x12U;
    uint16_t preambleLen = 8U;
    int8_t   txPowerDbm = 8;
    bool     crcEnabled = true;
};

struct LoraRxPacket {
    uint8_t data[128] = {0};
    size_t  len = 0;
    float   rssiDbm = 0.0f;
    float   snrDb = 0.0f;
};

class ILoraRadio {
public:
    virtual ~ILoraRadio() = default;

    virtual bool begin(const LoraRadioConfig& cfg) = 0;
    virtual bool transmit(const uint8_t* data, size_t len) = 0;
    virtual bool pollReceive(LoraRxPacket& outPkt) = 0;
    virtual bool isInitialized() const = 0;
};

} // namespace protocol
} // namespace mscb
