#include "EleroButton.h"
#include "esphome/core/log.h"

namespace elero {

static const char *const TAG = "elero.button";

void EleroButton::dump_config() {
    ESP_LOGCONFIG(TAG, "Elero Training Button");
}

void EleroButton::press_action() {
    switch (this->action_) {
        case ACTION_ENTER_PROG:
            this->cover_->enter_programming_mode();
            break;
        case ACTION_START_TRAINING:
            this->cover_->start_training();
            break;
        case ACTION_TRAIN_UP:
            this->cover_->train_up();
            break;
        case ACTION_TRAIN_DOWN:
            this->cover_->train_down();
            break;
        case ACTION_DELETE:
            this->cover_->delete_remote();
            break;
    }
}

} // namespace elero
