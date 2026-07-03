#include "elero.h"
#include "esphome/core/log.h"
#include "esphome/core/hal.h"

namespace elero {

static const char *const TAG = "elero";

void EleroHub::setup() {
    ESP_LOGI(TAG, "Setting up Elero Hub...");
    this->spi_setup();
    this->radio_ = new CC1101(this, this->gdo0_pin_, this->gdo2_pin_);
    this->radio_->set_raw_trace(this->raw_trace_);
    this->last_check_time_ = esphome::millis();
}

void EleroHub::loop() {
    if (this->radio_ == nullptr)
        return;

    // 1. Drain any received frame first so the radio is in a known idle/RX state
    //    before we attempt to transmit.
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

                // Only 0xCA is a status broadcast; eleropy ignores 0xC9 and others.
                if (result.typ == 0xCA) {
                    EleroCover *cover = this->find_cover(result.src);
                    if (cover != nullptr) {
                        cover->set_rx_state(result.payload[6]);
                    }
                }
            }
        }
    }

    // 2. Transmit any queued commands. checkBuffer() above already flushed
    //    any pending RX, and transmit() re-arms RX when done, so this is safe.
    this->process_tx_queue();

    uint32_t now = esphome::millis();

    // 3. Advance the P1/P2/P3 training sequencer if a step is due.
    if (this->training_.active && now >= this->training_.next_step_time) {
        this->training_step_();
    }

    // 4. Periodic status polling — one cover per second at the start of each
    //    check_freq cycle, matching eleropy's per-channel rotation.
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
    ESP_LOGCONFIG(TAG, "  Raw Trace: %s", this->raw_trace_ ? "true" : "false");
    ESP_LOGCONFIG(TAG, "  Registered Covers: %d", this->covers_.size());
    if (this->training_.active) {
        ESP_LOGCONFIG(TAG, "  Training: active (step %d, blind %02X:%02X:%02X ch %d)",
                      this->training_.step,
                      this->training_.blind_address[0],
                      this->training_.blind_address[1],
                      this->training_.blind_address[2],
                      this->training_.channel);
    }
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
    this->send_command_with_source(blind_address, channel, command,
                                   this->remote_addr_, channel);
}

void EleroHub::send_command_with_source(const uint8_t blind_address[3], uint8_t channel,
                                        EleroProtocol::CommandIndex command,
                                        const uint8_t source_addr[3], uint8_t source_channel) {
    PendingTx tx;
    tx.blind_address[0] = blind_address[0];
    tx.blind_address[1] = blind_address[1];
    tx.blind_address[2] = blind_address[2];
    tx.channel = channel;
    tx.command = command;
    tx.source_addr[0] = source_addr[0];
    tx.source_addr[1] = source_addr[1];
    tx.source_addr[2] = source_addr[2];
    tx.source_channel = source_channel;
    this->tx_queue_.push_back(tx);
}

void EleroHub::start_training(const uint8_t blind_address[3], uint8_t channel) {
    if (this->training_.active) {
        ESP_LOGW(TAG, "Training already in progress, ignoring start_training");
        return;
    }
    this->training_.active = true;
    this->training_.blind_address[0] = blind_address[0];
    this->training_.blind_address[1] = blind_address[1];
    this->training_.blind_address[2] = blind_address[2];
    this->training_.channel = channel;
    this->training_.step = 0;
    this->training_.next_step_time = esphome::millis();
    ESP_LOGI(TAG, "Training sequence started for blind %02X:%02X:%02X ch %d",
             blind_address[0], blind_address[1], blind_address[2], channel);
}

void EleroHub::training_step_() {
    switch (this->training_.step) {
        case 0:
            this->send_command(this->training_.blind_address, this->training_.channel,
                               EleroProtocol::CMD_IDX_P1);
            ESP_LOGI(TAG, "Training: sent P1");
            this->training_.next_step_time = esphome::millis() + 2100;
            this->training_.step = 1;
            break;
        case 1:
            this->send_command(this->training_.blind_address, this->training_.channel,
                               EleroProtocol::CMD_IDX_P2);
            ESP_LOGI(TAG, "Training: sent P2");
            this->training_.next_step_time = esphome::millis() + 500;
            this->training_.step = 2;
            break;
        case 2:
            this->send_command(this->training_.blind_address, this->training_.channel,
                               EleroProtocol::CMD_IDX_P3);
            ESP_LOGI(TAG, "Training: sent P3; sequence complete, now use Train Up/Down");
            this->training_.active = false;
            this->training_.step = 0;
            break;
        default:
            this->training_.active = false;
            this->training_.step = 0;
            break;
    }
}

void EleroHub::process_tx_queue() {
    while (!this->tx_queue_.empty()) {
        // If a frame is currently being received, let the next loop iteration
        //    drain it before we yank the radio into TX mode.
        if (this->radio_->is_rx_pending()) {
            ESP_LOGD(TAG, "deferring TX: RX frame pending");
            return;
        }
        const PendingTx &tx = this->tx_queue_.front();
        std::vector<uint8_t> msg = this->protocol_.construct_msg(
            tx.source_addr, tx.blind_address, tx.source_channel, tx.command, this->g_index_);
        // Send all retransmits back-to-back with no inter-packet delay, matching eleropy.
        for (uint8_t i = 0; i < this->retransmit_; i++) {
            this->radio_->transmit(msg);
        }
        this->tx_queue_.pop_front();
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
