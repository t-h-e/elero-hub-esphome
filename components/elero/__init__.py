import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import cover, spi, button
from esphome.const import CONF_ID
from esphome import pins

CODEOWNERS = ["@t-h-e"]
DEPENDENCIES = ["spi"]
AUTO_LOAD = ["cover", "button"]
MULTI_CONF = True

elero_ns = cg.esphome_ns.namespace("elero")
EleroHub = elero_ns.class_("EleroHub", cg.Component, spi.SPIDevice)
EleroCover = elero_ns.class_("EleroCover", cover.Cover, cg.Component)
EleroButton = elero_ns.class_("EleroButton", button.Button, cg.Component)

CONF_ELERO_ID = "elero_id"
CONF_GDO0_PIN = "gdo0_pin"
CONF_GDO2_PIN = "gdo2_pin"
CONF_REMOTE_ADDRESS = "remote_address"
CONF_RETRANSMIT = "retransmit"
CONF_CHECK_FREQ = "check_freq"
CONF_RAW_TRACE = "raw_trace"
CONF_TRAINED_REMOTE_ADDRESS = "trained_remote_address"
CONF_TRAINED_CHANNEL = "trained_channel"
CONF_OVERRIDE_REMOTE_ADDRESS = "override_remote_address"

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(EleroHub),
            cv.Required(CONF_GDO0_PIN): pins.internal_gpio_input_pin_schema,
            cv.Required(CONF_GDO2_PIN): pins.internal_gpio_input_pin_schema,
            cv.Required(CONF_REMOTE_ADDRESS): cv.All(
                cv.ensure_list(cv.uint8_t),
                cv.Length(min=3, max=3),
            ),
            cv.Optional(CONF_RETRANSMIT, default=3): cv.uint8_t,
            cv.Optional(CONF_CHECK_FREQ, default=300): cv.uint32_t,
            cv.Optional(CONF_RAW_TRACE, default=False): cv.boolean,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(spi.spi_device_schema(cs_pin_required=True))
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await spi.register_spi_device(var, config)

    gdo0 = await cg.gpio_pin_expression(config[CONF_GDO0_PIN])
    cg.add(var.set_gdo0_pin(gdo0))

    gdo2 = await cg.gpio_pin_expression(config[CONF_GDO2_PIN])
    cg.add(var.set_gdo2_pin(gdo2))

    addr = config[CONF_REMOTE_ADDRESS]
    cg.add(var.set_remote_address(addr[0], addr[1], addr[2]))

    cg.add(var.set_retransmit(config[CONF_RETRANSMIT]))
    cg.add(var.set_check_freq(config[CONF_CHECK_FREQ]))
    cg.add(var.set_raw_trace(config[CONF_RAW_TRACE]))
