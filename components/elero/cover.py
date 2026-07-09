import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import cover, button
from esphome.const import CONF_ID, CONF_NAME
from esphome.core import CORE, ID
from . import (
    CONF_ELERO_ID,
    CONF_TRAINED_REMOTE_ADDRESS,
    CONF_TRAINED_CHANNEL,
    CONF_OVERRIDE_REMOTE_ADDRESS,
    EleroHub,
    EleroCover,
    EleroButton,
    elero_ns,
)

CONF_ADDRESS = "address"
CONF_CHANNEL = "channel"
CONF_SUPPORTS_TILT = "supports_tilt"
CONF_OPEN_DURATION = "open_duration"
CONF_CLOSE_DURATION = "close_duration"

TRAINING_ACTIONS = {
    "enter_programming_mode": "ACTION_ENTER_PROG",
    "start_training": "ACTION_START_TRAINING",
    "train_up": "ACTION_TRAIN_UP",
    "train_down": "ACTION_TRAIN_DOWN",
    "delete": "ACTION_DELETE",
}

TRAINING_BUTTON_LABELS = {
    "enter_programming_mode": "Enter Programming Mode",
    "start_training": "Start Training",
    "train_up": "Train Up",
    "train_down": "Train Down",
    "delete": "Delete Remote",
}


def _trained_fields(config):
    has_addr = CONF_TRAINED_REMOTE_ADDRESS in config
    has_ch = CONF_TRAINED_CHANNEL in config
    if has_addr != has_ch:
        raise cv.Invalid(
            "trained_remote_address and trained_channel must both be set or both omitted"
        )
    return config


def _validate_exclusive_remote_source(config):
    if (CONF_TRAINED_REMOTE_ADDRESS in config) and (CONF_OVERRIDE_REMOTE_ADDRESS in config):
        raise cv.Invalid(
            "trained_remote_address and override_remote_address are mutually exclusive"
        )
    return config


CONFIG_SCHEMA = cover.cover_schema(EleroCover).extend(
    {
        cv.GenerateID(CONF_ELERO_ID): cv.use_id(EleroHub),
        cv.Required(CONF_ADDRESS): cv.All(
            cv.ensure_list(cv.uint8_t),
            cv.Length(min=3, max=3),
        ),
        cv.Required(CONF_CHANNEL): cv.uint8_t,
        cv.Optional(CONF_TRAINED_REMOTE_ADDRESS): cv.All(
            cv.ensure_list(cv.uint8_t),
            cv.Length(min=3, max=3),
        ),
        cv.Optional(CONF_TRAINED_CHANNEL): cv.uint8_t,
        cv.Optional(CONF_OVERRIDE_REMOTE_ADDRESS): cv.All(
            cv.ensure_list(cv.uint8_t),
            cv.Length(min=3, max=3),
        ),
        cv.Optional(CONF_SUPPORTS_TILT, default=False): cv.boolean,
        cv.Optional(CONF_OPEN_DURATION): cv.float_range(min=0.0),
        cv.Optional(CONF_CLOSE_DURATION): cv.float_range(min=0.0),
    }
).extend(cv.COMPONENT_SCHEMA)


def _final_validate(config):
    if CONF_TRAINED_REMOTE_ADDRESS not in config:
        return
    # add dynamic buttons to component count (ESPHOME_COMPONENT_COUNT) otherwise other components might get dropped
    cover_id = str(config[CONF_ID])
    for action in TRAINING_ACTIONS:
        CORE.component_ids.add(f"{cover_id}_{action}")


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    config = _trained_fields(config)
    config = _validate_exclusive_remote_source(config)
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await cover.register_cover(var, config)

    hub = await cg.get_variable(config[CONF_ELERO_ID])
    cg.add(var.set_hub(hub))

    addr = config[CONF_ADDRESS]
    cg.add(var.set_address(addr[0], addr[1], addr[2]))

    cg.add(var.set_channel(config[CONF_CHANNEL]))

    if CONF_TRAINED_REMOTE_ADDRESS in config:
        trained_addr = config[CONF_TRAINED_REMOTE_ADDRESS]
        cg.add(var.set_trained_remote_address(trained_addr[0], trained_addr[1], trained_addr[2]))
        cg.add(var.set_trained_channel(config[CONF_TRAINED_CHANNEL]))
        cg.add(var.set_has_trained_remote(True))

    if CONF_OVERRIDE_REMOTE_ADDRESS in config:
        override_addr = config[CONF_OVERRIDE_REMOTE_ADDRESS]
        cg.add(var.set_override_remote_address(override_addr[0], override_addr[1], override_addr[2]))
        cg.add(var.set_has_override_remote(True))

    cg.add(var.set_supports_tilt(config[CONF_SUPPORTS_TILT]))

    if CONF_OPEN_DURATION in config:
        cg.add(var.set_open_duration(int(config[CONF_OPEN_DURATION] * 1000)))
    if CONF_CLOSE_DURATION in config:
        cg.add(var.set_close_duration(int(config[CONF_CLOSE_DURATION] * 1000)))

    # Register with the hub *after* address/channel are set, since
    # register_cover() keys covers by blind address and rejects duplicates.
    cg.add(hub.register_cover(var))

    if CONF_TRAINED_REMOTE_ADDRESS in config:
        cover_name = config.get(CONF_NAME, config[CONF_ID])
        for action, action_enum in TRAINING_ACTIONS.items():
            label = TRAINING_BUTTON_LABELS[action]
            btn_id_str = f"{config[CONF_ID]}_{action}"
            btn_id = ID(btn_id_str, is_declaration=True, type=EleroButton)
            CORE.component_ids.add(btn_id_str)
            action_expr = elero_ns.enum(action_enum)
            btn = cg.new_Pvariable(btn_id, var, action_expr)
            btn_config = {
                CONF_ID: btn_id,
                CONF_NAME: f"{cover_name} {label}",
                cv.CONF_DISABLED_BY_DEFAULT: False,
            }
            await cg.register_component(btn, btn_config)
            await button.register_button(btn, btn_config)
