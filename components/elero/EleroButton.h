#pragma once

#include "esphome/core/component.h"
#include "esphome/components/button/button.h"
#include "EleroCover.h"

namespace elero {

enum TrainingAction : uint8_t {
    ACTION_ENTER_PROG = 0,
    ACTION_START_TRAINING = 1,
    ACTION_TRAIN_UP = 2,
    ACTION_TRAIN_DOWN = 3,
    ACTION_DELETE = 4,
};

class EleroButton : public esphome::button::Button, public esphome::Component {
public:
    EleroButton(EleroCover *cover, TrainingAction action)
        : cover_(cover), action_(action) {}

    void setup() override {}
    void dump_config() override;

protected:
    void press_action() override;

    EleroCover *cover_;
    TrainingAction action_;
};

} // namespace elero
