#include "EleroCover.h"
#include "elero.h"
#include "esphome/core/log.h"

namespace elero {

using namespace esphome::cover;

static const char *const TAG = "elero.cover";

void EleroCover::dump_config() {
    LOG_COVER("", "Elero Cover", this);
    ESP_LOGCONFIG(TAG, "  Address: %02X:%02X:%02X", this->blind_addr_[0], this->blind_addr_[1], this->blind_addr_[2]);
    ESP_LOGCONFIG(TAG, "  Channel: %d", this->channel_);
}

void EleroCover::setup() {
    auto restore = this->restore_state_();
    if (restore.has_value()) {
        restore->apply(this);
    } else {
        if (this->supports_position())
            this->position = 0.5f;
    }
}

void EleroCover::loop() {
    uint32_t now = esphome::millis();

    if (this->poll_intvl_ > 0 && this->current_operation == COVER_OPERATION_IDLE) {
        uint32_t intvl = this->poll_intvl_;

        if ((now > this->poll_offset_) && (now - this->poll_offset_ - this->last_poll_) > intvl) {
            this->commands_to_send_.push(EleroProtocol::CMD_IDX_CHECK);
            this->last_poll_ = now - this->poll_offset_;
        }
    }

    this->handle_commands();

    if ((this->current_operation != COVER_OPERATION_IDLE) && this->supports_position()) {
        this->recompute_position();
        if (this->target_active_ && this->is_at_target()) {
            if (this->target_position_ == COVER_OPEN || this->target_position_ == COVER_CLOSED) {
                // Full open/close: the motor stops itself at the limit switch
                // and no status broadcast is expected. Just snap to IDLE.
                this->position = (this->current_operation == COVER_OPERATION_OPENING)
                                     ? COVER_OPEN : COVER_CLOSED;
            } else {
                // Intermediate target: send STOP to halt the motor here.
                this->commands_to_send_.push(EleroProtocol::CMD_IDX_STOP);
            }
            this->current_operation = COVER_OPERATION_IDLE;
            this->target_active_ = false;
            this->publish_state();
        }

        if (now - this->last_publish_ > 1000) {
            this->publish_state(false);
            this->last_publish_ = now;
        }
    } else {
        // Keep the recompute baseline fresh while idle so that a transition
        // into a moving state (e.g. via an RX broadcast rather than via
        // start_movement()) doesn't compute a huge position delta from a
        // stale last_recompute_time_ on the next loop iteration.
        this->last_recompute_time_ = now;
    }
}

bool EleroCover::is_at_target() {
    switch (this->current_operation) {
        case COVER_OPERATION_OPENING:
            return this->position >= this->target_position_;
        case COVER_OPERATION_CLOSING:
            return this->position <= this->target_position_;
        case COVER_OPERATION_IDLE:
        default:
            return true;
    }
}

void EleroCover::send_command_to_hub(EleroProtocol::CommandIndex command) {
    if (this->has_override_remote_) {
        this->hub_->send_command_with_source(this->blind_addr_, this->channel_,
                                             command,
                                             this->override_remote_addr_, this->channel_);
    } else {
        this->hub_->send_command(this->blind_addr_, this->channel_, command);
    }
}

void EleroCover::handle_commands() {
    // Forward queued commands to the hub. The hub serializes all radio access
    // through its TX queue (drained after RX in EleroHub::loop), so no local
    // throttling or retransmit logic is needed here.
    while (!this->commands_to_send_.empty()) {
        this->send_command_to_hub(this->commands_to_send_.front());
        this->commands_to_send_.pop();
    }
}

CoverTraits EleroCover::get_traits() {
    auto traits = CoverTraits();
    traits.set_supports_stop(true);
    if (supports_position()) {
        traits.set_supports_position(true);
        traits.set_is_assumed_state(false);
    } else {
        traits.set_supports_position(false);
        traits.set_is_assumed_state(true);
    }
    traits.set_supports_toggle(true);
    traits.set_supports_tilt(this->supports_tilt_);
    return traits;
}

void EleroCover::set_rx_state(uint8_t state) {
    ESP_LOGV(TAG, "Got state: %s (0x%02x) for blind %02X:%02X:%02X",
             elero_state_name(state), state,
             this->blind_addr_[0], this->blind_addr_[1], this->blind_addr_[2]);

    float pos = this->position;
    // set tilt always to 0.0f as we never know tilt and elero can only open tilt further
    float current_tilt = 0.0f;
    CoverOperation op = this->current_operation;

    switch (state) {
        case ELERO_STATE_TOP:
            pos = COVER_OPEN;
            op = COVER_OPERATION_IDLE;
            break;
        case ELERO_STATE_TOP_TILT:
            if (!this->supports_position()) {
                pos = COVER_OPEN;
            }
            op = COVER_OPERATION_IDLE;
            break;
        case ELERO_STATE_BOTTOM:
        case ELERO_STATE_BOTTOM_INTERMEDIATE:
            pos = COVER_CLOSED;
            op = COVER_OPERATION_IDLE;
            break;
        case ELERO_STATE_INTERMEDIATE:
            op = COVER_OPERATION_IDLE;
            break;
        case ELERO_STATE_TILT:
            op = COVER_OPERATION_IDLE;
            break;
        case ELERO_STATE_BLOCKING:
        case ELERO_STATE_OVERHEATED:
        case ELERO_STATE_TIMEOUT:
            op = COVER_OPERATION_IDLE;
            break;
        case ELERO_STATE_START_MOVING_UP:
        case ELERO_STATE_MOVING_UP:
            op = COVER_OPERATION_OPENING;
            if (!this->supports_position()) {
                pos = COVER_OPEN;
            }
            break;
        case ELERO_STATE_START_MOVING_DOWN:
        case ELERO_STATE_MOVING_DOWN:
            op = COVER_OPERATION_CLOSING;
            if (!this->supports_position()) {
                pos = COVER_CLOSED;
            }
            break;
        case ELERO_STATE_STOPPED:
            op = COVER_OPERATION_IDLE;
            break;
        default:
            return;
    }

    if ((pos != this->position) || (op != this->current_operation) || (current_tilt != this->tilt)) {
        ESP_LOGD(TAG, "State changed for %02X:%02X:%02X: position %.2f->%.2f, tilt %.2f->%.2f, operation %d->%d (state %s/0x%02x)",
                 this->blind_addr_[0], this->blind_addr_[1], this->blind_addr_[2],
                 this->position, pos, this->tilt, current_tilt,
                 this->current_operation, op, elero_state_name(state), state);
        // An RX broadcast changed the operation (e.g. Tilt triggers MovingUp,
        // or the motor reports a move we didn't initiate via control()). The
        // auto-stop-on-target logic in loop() only applies to moves we
        // initiated, so drop any stale target here.
        if (op != this->current_operation) {
            this->target_active_ = false;
        }
        this->position = pos;
        this->tilt = current_tilt;
        this->current_operation = op;
        this->publish_state();
    }
}

void EleroCover::control(const CoverCall &call) {
    if (call.get_stop()) {
        this->start_movement(COVER_OPERATION_IDLE);
    }
    if (call.get_position().has_value()) {
        auto pos = *call.get_position();
        this->target_position_ = pos;
        this->target_active_ = true;
        if ((pos > this->position) || (pos == COVER_OPEN)) {
            this->start_movement(COVER_OPERATION_OPENING);
        } else {
            this->start_movement(COVER_OPERATION_CLOSING);
        }
    }
    if (this->supports_tilt_ && call.get_tilt().has_value()) {
        auto tilt = *call.get_tilt();
        if (tilt > 0) {
            this->commands_to_send_.push(EleroProtocol::CMD_IDX_TILT);
            this->tilt = 1.0f;
        } else {
            // TODO: should we send a down command as the real remote?
            this->tilt = 0.0f;
        }
    }
    if (call.get_toggle().has_value()) {
        if (this->current_operation != COVER_OPERATION_IDLE) {
            this->start_movement(COVER_OPERATION_IDLE);
        } else {
            if (this->position == COVER_CLOSED || this->last_operation_ == COVER_OPERATION_CLOSING) {
                this->target_position_ = COVER_OPEN;
                this->start_movement(COVER_OPERATION_OPENING);
            } else {
                this->target_position_ = COVER_CLOSED;
                this->start_movement(COVER_OPERATION_CLOSING);
            }
        }
    }
}

void EleroCover::start_movement(CoverOperation dir) {
    switch (dir) {
        case COVER_OPERATION_OPENING:
            ESP_LOGV(TAG, "Sending OPEN command");
            this->commands_to_send_.push(EleroProtocol::CMD_IDX_UP);
            this->tilt = 0.0f;
            this->last_operation_ = COVER_OPERATION_OPENING;
            break;
        case COVER_OPERATION_CLOSING:
            ESP_LOGV(TAG, "Sending CLOSE command");
            this->commands_to_send_.push(EleroProtocol::CMD_IDX_DOWN);
            this->tilt = 0.0f;
            this->last_operation_ = COVER_OPERATION_CLOSING;
            break;
        case COVER_OPERATION_IDLE:
            this->commands_to_send_.push(EleroProtocol::CMD_IDX_STOP);
            break;
    }

    if (dir == this->current_operation)
        return;

    this->current_operation = dir;
    this->movement_start_ = esphome::millis();
    this->last_recompute_time_ = esphome::millis();
    this->publish_state();
}

void EleroCover::recompute_position() {
    if (this->current_operation == COVER_OPERATION_IDLE)
        return;

    float dir;
    float action_dur;
    switch (this->current_operation) {
        case COVER_OPERATION_OPENING:
            dir = 1.0f;
            action_dur = this->open_duration_;
            break;
        case COVER_OPERATION_CLOSING:
            dir = -1.0f;
            action_dur = this->close_duration_;
            break;
        default:
            return;
    }

    const uint32_t now = esphome::millis();
    this->position += dir * (now - this->last_recompute_time_) / action_dur;
    this->position = esphome::clamp(this->position, 0.0f, 1.0f);
    this->last_recompute_time_ = now;
}

void EleroCover::enter_programming_mode() {
    if (!this->has_trained_remote_) {
        ESP_LOGE(TAG, "Cannot enter programming mode: trained_remote_address not configured");
        return;
    }
    ESP_LOGI(TAG, "Entering programming mode (Async from %02X:%02X:%02X ch %d)",
             this->trained_remote_addr_[0], this->trained_remote_addr_[1],
             this->trained_remote_addr_[2], this->trained_channel_);
    this->hub_->send_command_with_source(this->blind_addr_, this->trained_channel_,
                                         EleroProtocol::CMD_IDX_ASYNC,
                                         this->trained_remote_addr_, this->trained_channel_);
}

void EleroCover::start_training() {
    ESP_LOGI(TAG, "Starting training sequence (P1/P2/P3 from hub remote address)");
    this->hub_->start_training(this->blind_addr_, this->channel_);
}

void EleroCover::train_up() {
    ESP_LOGI(TAG, "Sending Pup");
    this->hub_->send_command(this->blind_addr_, this->channel_, EleroProtocol::CMD_IDX_PUP);
}

void EleroCover::train_down() {
    ESP_LOGI(TAG, "Sending Pdown");
    this->hub_->send_command(this->blind_addr_, this->channel_, EleroProtocol::CMD_IDX_PDOWN);
}

void EleroCover::delete_remote() {
    ESP_LOGI(TAG, "Sending Pdel (delete remote binding)");
    this->hub_->send_command(this->blind_addr_, this->channel_, EleroProtocol::CMD_IDX_PDEL);
}

bool EleroCover::supports_position() {
    return (this->open_duration_ > 0) && (this->close_duration_ > 0);
}

} // namespace elero
