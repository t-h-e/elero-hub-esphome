#pragma once

#include "esphome/components/spi/spi.h"
#include "esphome/core/gpio.h"

#include <vector>

namespace elero {

class CC1101 {
public:
    CC1101(esphome::spi::SPIDevice *spi, esphome::InternalGPIOPin *gdo0, esphome::InternalGPIOPin *gdo2);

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

    // Can only be set here directly
    bool rawTrace_ = false;

    esphome::spi::SPIDevice *spi_;
    esphome::InternalGPIOPin *gdo0_;
    esphome::InternalGPIOPin *gdo2_;
};

} // namespace elero
