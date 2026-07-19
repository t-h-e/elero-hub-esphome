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
    // Pre-seed the hub's own remote address counter, matching eleropy's __init__
    // which creates a gIndex entry for every configured remote. Per-cover
    // override_remote_address entries are auto-created on first use (see
    // get_g_index_).
    this->g_indices_[std::array<uint8_t, 3>{
        {this->remote_addr_[0], this->remote_addr_[1], this->remote_addr_[2]}}] = 1;
}

void EleroHub::loop() {
    if (this->radio_ == nullptr)
        return;

    // 1. Drain any received frames first so the radio is in a known idle/RX state
    //    before we attempt to transmit. checkBuffer() returns the entire RX FIFO
    //    contents (which may hold multiple frames, since the FIFO is only drained
    //    once per loop iteration and TX / other components delay the loop), so we
    //    parse consecutive frames until the buffer is exhausted.
    std::vector<uint8_t> rx_data = this->radio_->checkBuffer();
    size_t offset = 0;
    while (offset + 1 < rx_data.size()) {
        uint8_t len_field = rx_data[offset + 1];
        // Valid Elero frames have length field 0x1B (27) or 0x1D (29). Bail on
        // anything implausible so a corrupted FIFO can't loop forever.
        if (len_field < 0x1B || len_field > 0x1D) {
            ESP_LOGW(TAG, "discarding RX buffer at offset %u: implausible length field 0x%02X",
                     (unsigned) offset, len_field);
            break;
        }
        // frame_total = on-air frame (len_field + 1) + 2 CC1101 status bytes (rssi, lqi)
        size_t frame_total = (size_t) len_field + 3;
        // interpret_msg treats msg[0] as the (ignored) SPI status byte, so it needs
        // frame_total + 1 bytes. msg[msg_len-2]/msg[msg_len-1] are rssi/lqi of THIS
        // frame — passing a larger length would read the wrong trailer, so we must
        // bound msg_len to exactly this frame's slice.
        size_t needed = frame_total + 1;
        if (offset + needed > rx_data.size())
            break;

        EleroProtocol::InterpretedMsg result;
        if (this->protocol_.interpret_msg(rx_data.data() + offset, needed, result) && result.valid) {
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
        offset += frame_total;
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
                        cover->send_command_to_hub(EleroProtocol::CMD_IDX_CHECK);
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
    // At most one TX attempt per loop iteration. This keeps the hub loop
    // responsive to RX (which is drained at the top of loop()) even when the
    // queue is deep — each loop iteration does one RX drain + at most one TX
    // attempt + one poll step, then returns. Matches esphome-elero's design.
    if (this->tx_queue_.empty())
        return;

    // If a frame is currently being received, let the next loop iteration
    // drain it before we yank the radio into TX mode.
    if (this->radio_->is_rx_pending()) {
        ESP_LOGD(TAG, "deferring TX: RX frame pending");
        return;
    }

    uint32_t now = esphome::millis();
    PendingTx &tx = this->tx_queue_.front();

    // Throttle: respect next_attempt_time so we don't hammer the channel with
    // back-to-back retransmit attempts. On the first attempt (attempts==0) we
    // always proceed; the throttle applies only to retries.
    if (tx.attempts > 0 && now < tx.next_attempt_time)
        return;

    // Construct the frame lazily on the first attempt and cache it. This way
    // the per-remote counter is captured once per command and retries send the
    // exact same frame (same counter). construct_msg() increments the counter
    // in place via the reference returned by get_g_index_, so the counter for
    // the source remote advances when the frame is built — matching eleropy's
    // "one increment per construct_msg call" semantic. A failed-then-retried
    // command reuses the cached frame and does NOT re-increment.
    if (tx.attempts == 0) {
        uint8_t &g_index = this->get_g_index_(tx.source_addr);
        tx.cached_msg = this->protocol_.construct_msg(
            tx.source_addr, tx.blind_address, tx.source_channel, tx.command, g_index);
    }

    bool ok = this->radio_->transmit(tx.cached_msg);
    tx.attempts++;

    if (ok) {
        ESP_LOGD(TAG, "TX ok: %s -> blind %02X:%02X:%02X ch %d (cnt=%d, attempt %d/%d)",
                 EleroProtocol::command_name(tx.command),
                 tx.blind_address[0], tx.blind_address[1], tx.blind_address[2],
                 tx.channel,
                 tx.cached_msg.size() > 1 ? tx.cached_msg[1] : 0,
                 tx.attempts, this->retransmit_);
        this->tx_queue_.pop_front();
        return;
    }

    // Failure: schedule a retry (throttled) or give up after retransmit_ attempts.
    if (tx.attempts >= this->retransmit_) {
        ESP_LOGE(TAG, "TX failed for blind %02X:%02X:%02X ch %d after %d attempts, giving up",
                 tx.blind_address[0], tx.blind_address[1], tx.blind_address[2],
                 tx.channel, tx.attempts);
        this->tx_queue_.pop_front();
        return;
    }

    ESP_LOGW(TAG, "TX attempt %d/%d failed for blind %02X:%02X:%02X ch %d, will retry in %lums",
             tx.attempts, this->retransmit_,
             tx.blind_address[0], tx.blind_address[1], tx.blind_address[2],
             tx.channel, (unsigned long) ELERO_TX_THROTTLE_MS);
    tx.next_attempt_time = now + ELERO_TX_THROTTLE_MS;
}

EleroCover *EleroHub::find_cover(const uint8_t src[3]) {
    uint32_t key = ((uint32_t)src[0] << 16) | ((uint32_t)src[1] << 8) | src[2];
    auto it = this->address_to_cover_.find(key);
    if (it != this->address_to_cover_.end()) {
        return it->second;
    }
    return nullptr;
}

uint8_t &EleroHub::get_g_index_(const uint8_t source_addr[3]) {
    // std::map::operator[] auto-creates the entry with value 0 if missing; we
    // want first-use to start at 1 (matching eleropy's __init__), so we touch
    // up the value after the lookup. The returned reference is stable for the
    // lifetime of the map node, so construct_msg can increment it in place.
    std::array<uint8_t, 3> key{{source_addr[0], source_addr[1], source_addr[2]}};
    uint8_t &idx = this->g_indices_[key];
    if (idx == 0) {
        idx = 1;
    }
    return idx;
}

} // namespace elero
