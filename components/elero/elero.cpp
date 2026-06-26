#include "elero.h"
#include "esphome/core/log.h"
#include "esphome/core/hal.h"

namespace elero {

static const char *const TAG = "elero";

void EleroHub::setup() {
    ESP_LOGI(TAG, "Setting up Elero Hub...");
    this->spi_setup();
    this->radio_ = new CC1101(this, this->gdo0_pin_, this->gdo2_pin_);
    this->last_check_time_ = esphome::millis();
}

void EleroHub::loop() {
    if (this->radio_ == nullptr)
        return;

    std::vector<uint8_t> data = this->radio_->checkBuffer();
    if (!data.empty()) {
        EleroProtocol::InterpretedMsg result;
        if (this->protocol_.interpret_msg(data.data(), data.size(), result)) {
            if (result.valid) {
                ESP_LOGD(TAG, "rcv'd: len=%02d, cnt=%02d, typ=0x%02x, chl=%02d, "
                          "src=[%02X %02X %02X], bwd=[%02X %02X %02X], fwd=[%02X %02X %02X], "
                          "#dst=%02d, rssi=%.1f, lqi=%02d, crc=%02d",
                          result.length, result.cnt, result.typ, result.chl,
                          result.src[0], result.src[1], result.src[2],
                          result.bwd[0], result.bwd[1], result.bwd[2],
                          result.fwd[0], result.fwd[1], result.fwd[2],
                          result.dest_count, result.rssi, result.lqi, result.crc);

                if (result.typ == 0xD4) {
                    if (result.dests.size() > 0 &&
                        result.dests[0][0] == 0 && result.dests[0][1] == 0 && result.dests[0][2] == 0) {
                        ESP_LOGI(TAG, "Programming complete, sending Pdone");
                        this->send_command(result.src, result.chl, EleroProtocol::CMD_IDX_PDONE);
                    }
                }

                if (result.typ == 0xCA || result.typ == 0xC9) {
                    EleroCover *cover = this->find_cover(result.src);
                    if (cover != nullptr) {
                        cover->set_rx_state(result.payload[6]);
                    }
                }
            }
        }
    }

    uint32_t now = esphome::millis();
    if (!this->covers_.empty()) {
        uint32_t elapsed_s = (now - this->last_check_time_) / 1000;
        if (elapsed_s >= this->check_freq_ && !this->checking_) {
            this->checking_ = true;
            this->check_channel_ = 0;
            this->last_check_second_ = now;
        }
        if (this->checking_) {
            if (now - this->last_check_second_ >= 1000) {
                this->last_check_second_ = now;
                if (this->check_channel_ < this->covers_.size()) {
                    EleroCover *cover = this->covers_[this->check_channel_];
                    if (cover->get_channel() > 0) {
                        this->send_command(cover->get_blind_address_ptr(), cover->get_channel(),
                                           EleroProtocol::CMD_IDX_CHECK);
                    }
                    this->check_channel_++;
                }
                if (this->check_channel_ >= this->covers_.size()) {
                    this->checking_ = false;
                    this->last_check_time_ = now;
                }
            }
        }
    }
}

void EleroHub::dump_config() {
    ESP_LOGCONFIG(TAG, "Elero Hub:");
    ESP_LOGCONFIG(TAG, "  Remote Address: %02X:%02X:%02X",
                  this->remote_addr_[0], this->remote_addr_[1], this->remote_addr_[2]);
    ESP_LOGCONFIG(TAG, "  Retransmit: %d", this->retransmit_);
    ESP_LOGCONFIG(TAG, "  Check Frequency: %ds", this->check_freq_);
    ESP_LOGCONFIG(TAG, "  Registered Covers: %d", this->covers_.size());
}

void EleroHub::register_cover(EleroCover *cover) {
    uint32_t addr_key = cover->get_blind_address_key();
    if (this->address_to_cover_.find(addr_key) != this->address_to_cover_.end()) {
        ESP_LOGE(TAG, "A blind with address %02X:%02X:%02X is already registered",
                 cover->get_blind_address_ptr()[0],
                 cover->get_blind_address_ptr()[1],
                 cover->get_blind_address_ptr()[2]);
        return;
    }
    this->covers_.push_back(cover);
    this->address_to_cover_[addr_key] = cover;
    cover->set_poll_offset((this->covers_.size() - 1) * 5000);
}

void EleroHub::send_command(const uint8_t blind_address[3], uint8_t channel,
                             EleroProtocol::CommandIndex command) {
    std::vector<uint8_t> msg = this->protocol_.construct_msg(
        this->remote_addr_, blind_address, channel, command, this->g_index_);
    for (uint8_t i = 0; i < this->retransmit_; i++) {
        this->radio_->transmit(msg);
        esphome::delay_microseconds_safe(ELERO_DELAY_SEND_PACKETS * 1000);
    }
}

EleroCover *EleroHub::find_cover(const uint8_t src[3]) {
    uint32_t key = ((uint32_t)src[0] << 16) | ((uint32_t)src[1] << 8) | src[2];
    auto it = this->address_to_cover_.find(key);
    if (it != this->address_to_cover_.end()) {
        return it->second;
    }
    return nullptr;
}

} // namespace elero
