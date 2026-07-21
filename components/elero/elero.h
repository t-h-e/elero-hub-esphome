#pragma once

#include "esphome/core/component.h"
#include "esphome/components/spi/spi.h"
#include "esphome/core/gpio.h"
#include "cc1101.h"
#include "eleroProtocol.h"
#include "EleroCover.h"

#include <array>
#include <deque>
#include <map>
#include <vector>

namespace elero {

// State codes match eleropy's eleroState list exactly (index = code).
static const uint8_t ELERO_STATE_UNKNOWN = 0x00;
static const uint8_t ELERO_STATE_TOP = 0x01;
static const uint8_t ELERO_STATE_BOTTOM = 0x02;
static const uint8_t ELERO_STATE_INTERMEDIATE = 0x03;
static const uint8_t ELERO_STATE_TILT = 0x04;
static const uint8_t ELERO_STATE_BLOCKING = 0x05;
static const uint8_t ELERO_STATE_OVERHEATED = 0x06;
static const uint8_t ELERO_STATE_TIMEOUT = 0x07;
static const uint8_t ELERO_STATE_START_MOVING_UP = 0x08;
static const uint8_t ELERO_STATE_START_MOVING_DOWN = 0x09;
static const uint8_t ELERO_STATE_MOVING_UP = 0x0a;
static const uint8_t ELERO_STATE_MOVING_DOWN = 0x0b;
static const uint8_t ELERO_STATE_STOPPED = 0x0c;
static const uint8_t ELERO_STATE_TOP_TILT = 0x0d; // The name is probably wrong. This should be stopped contrary to eleropy
static const uint8_t ELERO_STATE_BOTTOM_INTERMEDIATE = 0x0e;
static const uint8_t ELERO_STATE_OFF = 0x0f;
static const uint8_t ELERO_STATE_ON = 0x10;

// Human-readable name for a blind state code, for logging.
inline const char *elero_state_name(uint8_t state) {
    switch (state) {
        case ELERO_STATE_UNKNOWN:             return "Unknown";
        case ELERO_STATE_TOP:                 return "Top";
        case ELERO_STATE_BOTTOM:              return "Bottom";
        case ELERO_STATE_INTERMEDIATE:        return "Intermediate";
        case ELERO_STATE_TILT:                return "Tilt";
        case ELERO_STATE_BLOCKING:            return "Blocking";
        case ELERO_STATE_OVERHEATED:          return "Overheated";
        case ELERO_STATE_TIMEOUT:             return "Timeout";
        case ELERO_STATE_START_MOVING_UP:     return "StartMovingUp";
        case ELERO_STATE_START_MOVING_DOWN:   return "StartMovingDown";
        case ELERO_STATE_MOVING_UP:           return "MovingUp";
        case ELERO_STATE_MOVING_DOWN:         return "MovingDown";
        case ELERO_STATE_STOPPED:             return "Stopped";
        case ELERO_STATE_TOP_TILT:            return "TopTilt";
        case ELERO_STATE_BOTTOM_INTERMEDIATE: return "BottomIntermediate";
        case ELERO_STATE_OFF:                 return "Off";
        case ELERO_STATE_ON:                  return "On";
        default:                              return "Invalid";
    }
}

static const uint32_t ELERO_POLL_INTERVAL_MOVING = 2000;
static const uint32_t ELERO_TIMEOUT_MOVEMENT = 120000;
// Minimum time between TX attempts on the same command, matching esphome-elero's
// ELERO_DELAY_SEND_PACKETS. Prevents back-to-back retransmits from saturating
// the channel and starving RX draining.
static const uint32_t ELERO_TX_THROTTLE_MS = 50;

class EleroHub : public esphome::spi::SPIDevice<esphome::spi::BIT_ORDER_MSB_FIRST,
                                                  esphome::spi::CLOCK_POLARITY_LOW,
                                                  esphome::spi::CLOCK_PHASE_LEADING,
                                                  esphome::spi::DATA_RATE_5MHZ>,
                  public esphome::Component {
public:
    void setup() override;
    void loop() override;
    void dump_config() override;
    float get_setup_priority() const override { return esphome::setup_priority::DATA; }

    void register_cover(EleroCover *cover);
    void send_command(const uint8_t blind_address[3], uint8_t channel, EleroProtocol::CommandIndex command);
    void send_command_with_source(const uint8_t blind_address[3], uint8_t channel,
                                  EleroProtocol::CommandIndex command,
                                  const uint8_t source_addr[3], uint8_t source_channel);
    void start_training(const uint8_t blind_address[3], uint8_t channel);

    void set_gdo0_pin(esphome::InternalGPIOPin *pin) { gdo0_pin_ = pin; }
    void set_gdo2_pin(esphome::InternalGPIOPin *pin) { gdo2_pin_ = pin; }
    void set_remote_address(uint8_t a, uint8_t b, uint8_t c) {
        remote_addr_[0] = a;
        remote_addr_[1] = b;
        remote_addr_[2] = c;
    }
    void set_retransmit(uint8_t retransmit) { retransmit_ = retransmit; }
    void set_check_freq(uint32_t check_freq) { check_freq_ = check_freq; }
    void set_raw_trace(bool raw_trace) { raw_trace_ = raw_trace; }

private:
    struct PendingTx {
        uint8_t blind_address[3];
        uint8_t channel;
        EleroProtocol::CommandIndex command;
        uint8_t source_addr[3];
        uint8_t source_channel;
        // Retry state. attempts=0 means "frame not yet constructed". On the
        // first attempt we build the frame (capturing the current g_index_) and
        // cache it; on retry we reuse the cached frame so the counter stays
        // consistent with what was already (possibly) sent on-air.
        uint8_t attempts{0};
        uint32_t next_attempt_time{0};
        std::vector<uint8_t> cached_msg;
    };

    struct TrainingState {
        bool active{false};
        uint8_t blind_address[3]{};
        uint8_t channel{0};
        uint8_t step{0};
        uint32_t next_step_time{0};
    };

    CC1101 *radio_{nullptr};
    EleroProtocol protocol_;
    std::vector<EleroCover *> covers_;
    std::map<uint32_t, EleroCover *> address_to_cover_;
    std::deque<PendingTx> tx_queue_;
    uint8_t remote_addr_[3] = {0, 0, 0};
    uint8_t retransmit_{3};
    uint32_t check_freq_{300};
    // Per-remote frame counter, keyed by the 3-byte remote (source) address.
    // Matches eleropy's gIndex dict: each emulated remote has its own counter
    // so two covers simulating different remotes don't share a counter, and
    // two covers simulating the same remote do share it (so they don't emit
    // duplicate counter values that a strict blind might reject). Entries are
    // auto-created with value 1 on first use (see get_g_index_).
    std::map<std::array<uint8_t, 3>, uint8_t> g_indices_;
    uint32_t last_check_time_{0};
    uint32_t last_check_second_{0};
    uint8_t check_channel_{0};
    bool checking_{false};
    bool raw_trace_{false};
    TrainingState training_;

    esphome::InternalGPIOPin *gdo0_pin_{nullptr};
    esphome::InternalGPIOPin *gdo2_pin_{nullptr};

    EleroCover *find_cover(const uint8_t src[3]);
    void process_tx_queue();
    void training_step_();
    // Look up (or auto-create with value 1) the per-remote frame counter for the
    // given source address. Returns a reference to the map's value so callers
    // (construct_msg) can increment it in place.
    uint8_t &get_g_index_(const uint8_t source_addr[3]);
};

} // namespace elero
