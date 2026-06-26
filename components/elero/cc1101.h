#pragma once

#include "esphome/components/spi/spi.h"
#include "esphome/core/gpio.h"

#include <vector>

namespace elero {

class CC1101 {
public:
    CC1101(esphome::spi::SPIDevice<esphome::spi::BIT_ORDER_MSB_FIRST,
                                     esphome::spi::CLOCK_POLARITY_LOW,
                                     esphome::spi::CLOCK_PHASE_LEADING,
                                     esphome::spi::DATA_RATE_5MHZ> *spi,
           esphome::InternalGPIOPin *gdo0, esphome::InternalGPIOPin *gdo2);

    void set_raw_trace(bool raw) { rawTrace_ = raw; }
    bool is_rx_pending() const { return pktRec_; }

private:

    // Timeout constants (nanoseconds)
    static constexpr uint64_t TIMEOUT_NS = 50000000;

    static void gdo2Int(CC1101 *arg);

    void transmit(const std::vector<uint8_t>& msg);

    std::vector<uint8_t> checkBuffer();

    void writeCmd(uint8_t cmd);
    void writeReg(uint8_t reg, uint8_t val);
    void writeBuf(const std::vector<uint8_t>& buf);
    uint8_t readReg(uint8_t reg);
    std::vector<uint8_t> readBuf(uint8_t addr, int length);
    bool pinVal(esphome::InternalGPIOPin *pin);

    bool pktRec_ = false;

    bool rawTrace_ = false;

    esphome::spi::SPIDevice<esphome::spi::BIT_ORDER_MSB_FIRST,
                             esphome::spi::CLOCK_POLARITY_LOW,
                             esphome::spi::CLOCK_PHASE_LEADING,
                             esphome::spi::DATA_RATE_5MHZ> *spi_;
    esphome::InternalGPIOPin *gdo0_;
    esphome::InternalGPIOPin *gdo2_;
};

} // namespace elero
