#pragma once

#include "esphome/core/component.h"
#include "esphome/components/cover/cover.h"
#include "eleroProtocol.h"

#include <queue>

namespace elero {

class EleroHub;

class EleroCover : public esphome::cover::Cover, public esphome::Component {
public:
    void setup() override;
    void loop() override;
    void dump_config() override;
    float get_setup_priority() const override { return esphome::setup_priority::DATA; }

    esphome::cover::CoverTraits get_traits() override;

    void set_hub(EleroHub *hub) { hub_ = hub; }
    void set_address(uint8_t a, uint8_t b, uint8_t c) {
        blind_addr_[0] = a;
        blind_addr_[1] = b;
        blind_addr_[2] = c;
    }
    void set_channel(uint8_t channel) { channel_ = channel; }
    void set_open_duration(uint32_t dur) { open_duration_ = dur; }
    void set_close_duration(uint32_t dur) { close_duration_ = dur; }
    void set_poll_interval(uint32_t intvl) { poll_intvl_ = intvl; }
    void set_supports_tilt(bool tilt) { supports_tilt_ = tilt; }
    void set_poll_offset(uint32_t offset) { poll_offset_ = offset; }
    void set_trained_remote_address(uint8_t a, uint8_t b, uint8_t c) {
        trained_remote_addr_[0] = a;
        trained_remote_addr_[1] = b;
        trained_remote_addr_[2] = c;
    }
    void set_trained_channel(uint8_t channel) { trained_channel_ = channel; }
    void set_has_trained_remote(bool has) { has_trained_remote_ = has; }
    void set_override_remote_address(uint8_t a, uint8_t b, uint8_t c) {
        override_remote_addr_[0] = a;
        override_remote_addr_[1] = b;
        override_remote_addr_[2] = c;
    }
    void set_has_override_remote(bool has) { has_override_remote_ = has; }

    void send_command_to_hub(EleroProtocol::CommandIndex command);

    void set_rx_state(uint8_t state);
    void handle_commands();
    void recompute_position();
    void start_movement(esphome::cover::CoverOperation op);
    bool is_at_target();

    void enter_programming_mode();
    void start_training();
    void train_up();
    void train_down();
    void delete_remote();

    const uint8_t *get_blind_address_ptr() const { return blind_addr_; }
    uint32_t get_blind_address_key() const {
        return ((uint32_t)blind_addr_[0] << 16) | ((uint32_t)blind_addr_[1] << 8) | blind_addr_[2];
    }
    uint8_t get_channel() const { return channel_; }

protected:
    void control(const esphome::cover::CoverCall &call) override;

    EleroHub *hub_{nullptr};
    uint8_t blind_addr_[3] = {0, 0, 0};
    uint8_t channel_{0};
    uint8_t trained_remote_addr_[3] = {0, 0, 0};
    uint8_t trained_channel_{0};
    bool has_trained_remote_{false};
    uint8_t override_remote_addr_[3] = {0, 0, 0};
    bool has_override_remote_{false};
    uint32_t open_duration_{0};
    uint32_t close_duration_{0};
    uint32_t poll_intvl_{0};
    uint32_t poll_offset_{0};
    uint32_t last_poll_{0};
    uint32_t movement_start_{0};
    uint32_t last_publish_{0};
    uint32_t last_recompute_time_{0};
    float target_position_{0};
    bool supports_tilt_{false};
    bool target_active_{false};
    esphome::cover::CoverOperation last_operation_{esphome::cover::COVER_OPERATION_OPENING};
    std::queue<EleroProtocol::CommandIndex> commands_to_send_;

private:
    bool supports_position();
};

} // namespace elero
