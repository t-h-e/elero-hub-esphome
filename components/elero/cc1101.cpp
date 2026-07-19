#include "cc1101.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace elero {

static const char *const TAG = "cc1101";

CC1101::CC1101(esphome::spi::SPIDevice<esphome::spi::BIT_ORDER_MSB_FIRST,
                                        esphome::spi::CLOCK_POLARITY_LOW,
                                        esphome::spi::CLOCK_PHASE_LEADING,
                                        esphome::spi::DATA_RATE_5MHZ> *spi,
                esphome::InternalGPIOPin *gdo0, esphome::InternalGPIOPin *gdo2) : spi_(spi), gdo0_(gdo0), gdo2_(gdo2) {
    gdo2_->attach_interrupt(CC1101::gdo2Int, this, esphome::gpio::INTERRUPT_FALLING_EDGE);

    pktRec_ = false;

    writeCmd(0x30);
    writeCmd(0x36);

    writeReg(0x0B, 0x08);
    writeReg(0x0C, 0x00);
    writeReg(0x0D, 0x21);
    writeReg(0x0E, 0x71); // 71 may need tweaking
    writeReg(0x0F, 0xC0); // 7A may need tweaking
    writeReg(0x10, 0x7B);
    writeReg(0x11, 0x83);
    writeReg(0x12, 0x13); // MDMCFG2 Modem Configuration 0x13
    writeReg(0x13, 0x52);
    writeReg(0x14, 0xF8);
    writeReg(0x0A, 0x00);
    writeReg(0x15, 0x43);
    writeReg(0x21, 0xB6);
    writeReg(0x22, 0x10);
    writeReg(0x18, 0x18);
    writeReg(0x17, 0x3F);
    writeReg(0x19, 0x1D);
    writeReg(0x1A, 0x1F);
    writeReg(0x1B, 0xC7);
    writeReg(0x1C, 0x00);
    writeReg(0x1D, 0xB2);
    writeReg(0x23, 0xEA);
    writeReg(0x24, 0x2A);
    writeReg(0x25, 0x00);
    writeReg(0x26, 0x1F);
    writeReg(0x29, 0x59);
    writeReg(0x2C, 0x81);
    writeReg(0x2D, 0x35);
    writeReg(0x2E, 0x09);
    writeReg(0x00, 0x06);
    writeReg(0x02, 0x09);
    writeReg(0x07, 0x8C); // only pkts that pass CRC check
    writeReg(0x08, 0x45);
    writeReg(0x09, 0x00);
    writeReg(0x06, 0x3C);
    writeReg(0x04, 0xD3);
    writeReg(0x05, 0x91);
    writeReg(0x7E, 0xC2);
    for (int i = 0; i < 8; i++) {
        writeReg(0x3E, 0xC0); // full power
    }
    writeCmd(0x34);

    ESP_LOGI(TAG, "check 0x%02X", readReg(0x8E));
    ESP_LOGI(TAG, "Waiting for clear channel...");
    uint32_t wait_start = esphome::millis();
    while (pinVal(gdo0_) == 0) {
        esphome::delay_microseconds_safe(100);
        if (esphome::millis() - wait_start > 1000) {
            ESP_LOGW(TAG, "channel not clear after 1s, continuing anyway");
            // TODO: should we make sure this happens outside the setup loop? to avoid a boot loop?
            //  should we do it somehow in the EleroHub::loop instead somehow?
            break;
        }
    }
    ESP_LOGI(TAG, "channel cleared");
}

void IRAM_ATTR CC1101::gdo2Int(CC1101 *arg) {
    arg->pktRec_ = true;
}

bool CC1101::wait_idle() {
    uint8_t timeout = 200;
    while ((this->readStatus(0x35) != 0x01) && (--timeout != 0)) {
        esphome::delay_microseconds_safe(200);
    }
    if (timeout == 0) {
        ESP_LOGE(TAG, "Timed out waiting for IDLE: MARCSTATE=0x%02X", this->readStatus(0x35));
        return false;
    }
    return true;
}

bool CC1101::wait_rx() {
    uint8_t timeout = 200;
    while ((this->readStatus(0x35) != 0x0D) && (--timeout != 0)) {
        esphome::delay_microseconds_safe(200);
    }
    if (timeout == 0) {
        ESP_LOGE(TAG, "Timed out waiting for RX: MARCSTATE=0x%02X", this->readStatus(0x35));
        return false;
    }
    return true;
}

bool CC1101::wait_tx() {
    uint8_t timeout = 200;
    while ((this->readStatus(0x35) != 0x13) && (--timeout != 0)) {
        esphome::delay_microseconds_safe(200);
    }
    if (timeout == 0) {
        ESP_LOGE(TAG, "Timed out waiting for TX: MARCSTATE=0x%02X", this->readStatus(0x35));
        return false;
    }
    return true;
}

bool CC1101::transmit(const std::vector<uint8_t>& msg) {
    ESP_LOGV(TAG, "transmit %d bytes", (int) msg.size());
    // SIDLE first, then wait for the state machine to actually reach IDLE before
    // issuing SFRX/SFTX/SRX. Without wait_idle() the strobes are issued while
    // the radio is still mid-transition, which leaves the RX frontend in a state
    // where MARCSTATE reports RX (0x0D) but the sync-word detector never fires —
    // the radio goes deaf until the next SIDLE. This was the root cause of
    // status broadcasts being missed after a successful reception.
    writeCmd(0x36);  // SIDLE
    if (!this->wait_idle()) {
        this->flush_and_rx_();
        return false;
    }
    writeCmd(0x3A);  // SFRX
    writeCmd(0x3B);  // SFTX
    writeCmd(0x34);  // SRX
    if (!this->wait_rx()) {
        this->flush_and_rx_();
        return false;
    }

    uint32_t start = esphome::millis();
    while (pinVal(gdo0_) == false && (esphome::millis() - start) < 50) {
        esphome::delay_microseconds_safe(5000);
    }

    if (pinVal(gdo0_) == false) {
        ESP_LOGW(TAG, "TX clear-channel timeout");
        this->flush_and_rx_();
        return false;
    }

    std::vector<uint8_t> msgCopy(msg);
    msgCopy.insert(msgCopy.begin(), 0x7F);
    writeBuf(msgCopy);

    esphome::delay_microseconds_safe(40);
    writeCmd(0x35);  // STX
    if (!this->wait_tx()) {
        this->flush_and_rx_();
        return false;
    }
    // Wait for TX to complete by polling MARCSTATE until it leaves TX (0x13).
    // GDO0 (IOCFG0=0x06) asserts HIGH on sync-word TX and falls at end of packet,
    // but it starts LOW before TX begins — so polling GDO0 for "LOW" returns
    // immediately (before the packet is sent). MARCSTATE is the authoritative
    // signal: with MCSM1.TXOFF_MODE=3, the radio auto-returns to RX (0x0D) after
    // the frame is fully transmitted. We poll for that transition.
    uint8_t timeout = 200;
    uint8_t state = this->readStatus(0x35);
    while (state == 0x13 && (--timeout != 0)) {
        esphome::delay_microseconds_safe(200);
        state = this->readStatus(0x35);
    }
    if (timeout == 0) {
        ESP_LOGE(TAG, "Timed out waiting for TX to complete: MARCSTATE=0x%02X", state);
        this->flush_and_rx_();
        return false;
    }

    // Verify TX FIFO is fully drained — the only authoritative success check.
    // A non-zero TXBYTES after the radio left TX state means the frame didn't
    // fully go out.
    uint8_t bytes_left = this->readStatus(0x3A) & 0x7F;  // 0x3A = TXBYTES status reg
    if (bytes_left != 0) {
        ESP_LOGW(TAG, "TX incomplete: %d bytes left in TX FIFO", bytes_left);
        this->flush_and_rx_();
        return false;
    }

    // After TX, MCSM1.TXOFF_MODE=3 auto-returns to RX; no explicit SRX needed,
    // but we wait for it so the radio is definitely listening before we return.
    if (!this->wait_rx()) {
        this->flush_and_rx_();
        return false;
    }

    if (this->rawTrace_) {
        ESP_LOGD(TAG, "sent:");
        for (int i = 0; i < msg.size(); i++) {
            ESP_LOGD(TAG, "byte %02X", msg[i]);
        }
    }
    ESP_LOGV(TAG, "TX ok: %d bytes sent", (int) msg.size());
    return true;
}

void CC1101::flush_and_rx_() {
    // SIDLE -> wait_idle -> SFRX -> SFTX -> SRX -> wait_rx. Same sequence as
    // the post-RX flush in checkBuffer(). Used to recover from a failed TX
    // (timeout, incomplete, etc.) so the radio is in a known RX state before
    // the next operation.
    writeCmd(0x36);  // SIDLE
    this->wait_idle();
    writeCmd(0x3A);  // SFRX
    writeCmd(0x3B);  // SFTX
    writeCmd(0x34);  // SRX
    this->wait_rx();
}

std::vector<uint8_t> CC1101::checkBuffer() {
    std::vector<uint8_t> data;

    if (pktRec_) {
        esphome::delay_microseconds_safe(20);
        pktRec_ = false;

        uint8_t bytes_in_fifo = readReg(0xFB);
        if (bytes_in_fifo >= 20 && bytes_in_fifo < 30 && this->rawTrace_) {
            std::vector<uint8_t> d = readBuf(0xFF,bytes_in_fifo+1);
            ESP_LOGD(TAG, "read:");
            for (int i = 0; i < d.size(); i++) {
                ESP_LOGD(TAG, "byte %02X", d[i]);
            }
        }

        if (bytes_in_fifo >= 30) {
            data = readBuf(0xFF, bytes_in_fifo + 1);
            ESP_LOGI(TAG, "Received %d bytes", (int) data.size());

            if (this->rawTrace_) {
                ESP_LOGD(TAG, "read:");
                for (int i = 0; i < data.size(); i++) {
                    ESP_LOGD(TAG, "byte %02X", data[i]);
                }
            }
        }

        // Flush FIFOs and re-arm RX. SIDLE must be followed by wait_idle() or
        // the subsequent SFRX/SFTX/SRX strobes are issued while the state machine
        // is still transitioning, which leaves the receiver deaf (MARCSTATE
        // reports RX but the sync-word detector never fires). This was the root
        // cause of status broadcasts going missing after a successful reception.
        writeCmd(0x36);  // SIDLE
        this->wait_idle();
        writeCmd(0x3A);  // SFRX — flush RX FIFO
        writeCmd(0x3B);  // SFTX — flush TX FIFO
        writeCmd(0x34);  // SRX
        this->wait_rx();
    }

    return data;
}

void CC1101::writeCmd(uint8_t cmd) {
    spi_->enable();
    spi_->write_byte(cmd);
    spi_->disable();
    esphome::delay_microseconds_safe(40);
}

void CC1101::writeReg(uint8_t reg, uint8_t val) {
    uint8_t regVal[] = {reg, val};
    spi_->enable();
    spi_->write_array(regVal, 2);
    spi_->disable();
    esphome::delay_microseconds_safe(20);
}

void CC1101::writeBuf(const std::vector<uint8_t>& buf) {
    spi_->enable();
    spi_->write_array(buf);
    spi_->disable();
}

uint8_t CC1101::readReg(uint8_t reg) {
    spi_->enable();
    // First transfer sends the address and returns the status byte (discarded).
    // Second transfer clocks out the actual register value.
    // Both transfers send reg, matching the ESP Python spi.read(2, reg) behavior.
    spi_->transfer_byte(reg);
    uint8_t val = spi_->transfer_byte(reg);
    spi_->disable();
    return val;
}

uint8_t CC1101::readStatus(uint8_t addr) {
    // Status-register burst read: send addr | 0xC0, then read one byte.
    // This returns the register value AND the chip status byte is available on
    // the first transfer (discarded here). The key difference vs. readReg is
    // that status registers (0x30-0x3D) must be read with the burst bit set,
    // otherwise the value is not updated.
    spi_->enable();
    spi_->transfer_byte(addr | 0xC0);
    uint8_t val = spi_->transfer_byte(addr | 0xC0);
    spi_->disable();
    return val;
}

std::vector<uint8_t> CC1101::readBuf(uint8_t addr, int length) {
    std::vector<uint8_t> buf(length);
    std::fill(buf.begin(), buf.end(), addr);

    spi_->enable();
    spi_->transfer_array(buf.data(), length);
    spi_->disable();
    return buf;
}

bool CC1101::pinVal(esphome::InternalGPIOPin *pin) {
    return pin->digital_read();
}

} // namespace elero
