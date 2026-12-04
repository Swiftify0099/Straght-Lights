#include "sx1278_radio.h"

#if defined(ARDUINO)
namespace mscb {
namespace protocol {

volatile bool Sx1278RadioDriver::rxFlag_ = false;

void IRAM_ATTR Sx1278RadioDriver::onDio0Rise() {
    rxFlag_ = true;
}

Sx1278RadioDriver::Sx1278RadioDriver(SPIClass& spi, int8_t sck, int8_t miso, int8_t mosi,
                                     int8_t nss, int8_t rst, int8_t dio0)
    : spi_(spi), sck_(sck), miso_(miso), mosi_(mosi),
      nss_(nss), rst_(rst), dio0_(dio0) {}

bool Sx1278RadioDriver::begin(const LoraRadioConfig& cfg) {
    spi_.begin(sck_, miso_, mosi_, nss_);
    pinMode(nss_, OUTPUT);
    digitalWrite(nss_, HIGH);

    delete radio_;
    delete module_;
    module_ = new Module(nss_, dio0_, rst_, RADIOLIB_NC, spi_);
    radio_ = new SX1278(module_);

#if defined(RADIOLIB_VERSION_MAJOR) && (RADIOLIB_VERSION_MAJOR >= 8)
    ConfigLoRa_t loraCfg{};
    loraCfg.frequency = cfg.freqHz;
    loraCfg.bandwidth = cfg.bandwidthHz;
    loraCfg.spreadingFactor = cfg.spreadingFactor;
    loraCfg.codingRate = cfg.codingRate;
    loraCfg.syncWord = cfg.syncWord;
    loraCfg.power = cfg.txPowerDbm;
    loraCfg.preambleLength = cfg.preambleLen;
    lastStatus_ = radio_->begin(loraCfg);
#else
    const float freqMhz = static_cast<float>(cfg.freqHz) / 1000000.0f;
    const float bwKhz = static_cast<float>(cfg.bandwidthHz) / 1000.0f;

    lastStatus_ = radio_->begin(
        freqMhz,
        bwKhz,
        cfg.spreadingFactor,
        cfg.codingRate,
        cfg.syncWord,
        cfg.txPowerDbm,
        cfg.preambleLen,
        0 /* AGC auto */);
#endif

    if (lastStatus_ != RADIOLIB_ERR_NONE) {
        initialized_ = false;
        return false;
    }

    lastStatus_ = radio_->setCRC(cfg.crcEnabled);
    if (lastStatus_ != RADIOLIB_ERR_NONE) {
        initialized_ = false;
        return false;
    }

    rxFlag_ = false;
#if defined(RADIOLIB_VERSION_MAJOR) && (RADIOLIB_VERSION_MAJOR >= 8)
    radio_->setDio0Action(onDio0Rise, RISING);
#else
    radio_->setPacketReceivedAction(onDio0Rise);
#endif
    lastStatus_ = radio_->startReceive();
    initialized_ = (lastStatus_ == RADIOLIB_ERR_NONE);
    return initialized_;
}

bool Sx1278RadioDriver::transmit(const uint8_t* data, size_t len) {
    if (!initialized_ || !radio_ || !data || len == 0 || len > 128U) {
        return false;
    }
    rxFlag_ = false;
    lastStatus_ = radio_->transmit(const_cast<uint8_t*>(data), len);
    const bool txOk = (lastStatus_ == RADIOLIB_ERR_NONE);

    // Always return radio to RX mode
#if defined(RADIOLIB_VERSION_MAJOR) && (RADIOLIB_VERSION_MAJOR >= 8)
    radio_->setDio0Action(onDio0Rise, RISING);
#else
    radio_->setPacketReceivedAction(onDio0Rise);
#endif
    const int16_t rxSt = radio_->startReceive();
    if (rxSt != RADIOLIB_ERR_NONE && txOk) {
        lastStatus_ = rxSt;
    }
    return txOk;
}

bool Sx1278RadioDriver::pollReceive(LoraRxPacket& outPkt) {
    if (!initialized_ || !radio_ || !rxFlag_) {
        return false;
    }
    rxFlag_ = false;

    const size_t pktLen = radio_->getPacketLength();
    if (pktLen == 0 || pktLen > sizeof(outPkt.data)) {
        radio_->startReceive();
        return false;
    }

    lastStatus_ = radio_->readData(outPkt.data, pktLen);
    if (lastStatus_ == RADIOLIB_ERR_NONE) {
        outPkt.len = pktLen;
        outPkt.rssiDbm = radio_->getRSSI();
        outPkt.snrDb = radio_->getSNR();
        radio_->startReceive();
        return true;
    }

    radio_->startReceive();
    return false;
}

} // namespace protocol
} // namespace mscb
#endif
