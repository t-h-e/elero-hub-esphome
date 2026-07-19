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

    // Send one frame. Returns true only on verified success: GDO0 clear-channel
    // asserted, STX accepted, TX state reached, GDO0 fell (TX done), and TX FIFO
    // fully drained (TXBYTES == 0). On any failure the radio is flushed and
    // re-armed to RX before returning false. Caller is responsible for retry.
    bool transmit(const std::vector<uint8_t>& msg);

    std::vector<uint8_t> checkBuffer();

    // Burst-mode status-register read. 0x35 = MARCSTATE, 0x3B = RXBYTES, 0x3A =
    // TXBYTES. Used by wait_idle/wait_rx/wait_tx to poll the state machine;
    // status registers (0x30-0x3D) must be read with the burst bit (0xC0) set
    // or values are stale.
    uint8_t readStatus(uint8_t addr);

    // State-machine wait helpers. CC1101 command strobes are only valid in
    // specific MARC states; issuing SFRX/SFTX/SRX before the radio has actually
    // reached IDLE after SIDLE leaves the receiver frontend in an inconsistent
    // state where the sync-word detector stops firing (MARCSTATE still reports
    // RX, but no packets are ever received). These polls block until the state
    // machine settles, with a bounded timeout. Mirrors esphome-elero's
    // wait_idle()/wait_rx()/wait_tx().
    bool wait_idle();
    bool wait_rx();
    bool wait_tx();

private:

    // Timeout constants (nanoseconds)
    static constexpr uint64_t TIMEOUT_NS = 50000000;

    static void gdo2Int(CC1101 *arg);

    // Recover from a failed TX: SIDLE -> wait_idle -> SFRX -> SFTX -> SRX ->
    // wait_rx. Leaves the radio in a clean RX state.
    void flush_and_rx_();
    // Wait for GDO0 to fall (end of TX). Returns false on timeout.
    bool wait_tx_done_();

    void writeCmd(uint8_t cmd);
    void writeReg(uint8_t reg, uint8_t val);
    void writeBuf(const std::vector<uint8_t>& buf);
    uint8_t readReg(uint8_t reg);
    std::vector<uint8_t> readBuf(uint8_t addr, int length);
    bool pinVal(esphome::InternalGPIOPin *pin);

    // ISR-shared flag: must be volatile so the compiler re-reads it in
    // checkBuffer()/is_rx_pending() after the ISR sets it.
    volatile bool pktRec_ = false;

    bool rawTrace_ = false;

    esphome::spi::SPIDevice<esphome::spi::BIT_ORDER_MSB_FIRST,
                             esphome::spi::CLOCK_POLARITY_LOW,
                             esphome::spi::CLOCK_PHASE_LEADING,
                             esphome::spi::DATA_RATE_5MHZ> *spi_;
    esphome::InternalGPIOPin *gdo0_;
    esphome::InternalGPIOPin *gdo2_;
};

} // namespace elero
