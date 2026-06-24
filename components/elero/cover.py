import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import cover
from esphome.const import CONF_ID
from . import CONF_ELERO_ID, EleroHub, EleroCover

CONF_ADDRESS = "address"
CONF_CHANNEL = "channel"

CONFIG_SCHEMA = cover.cover_schema(EleroCover).extend(
    {
        cv.GenerateID(CONF_ELERO_ID): cv.use_id(EleroHub),
        cv.Required(CONF_ADDRESS): cv.All(
            cv.ensure_list(cv.uint8_t),
            cv.Length(min=3, max=3),
        ),
        cv.Required(CONF_CHANNEL): cv.uint8_t,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await cover.register_cover(var, config)

    hub = await cg.get_variable(config[CONF_ELERO_ID])
    cg.add(var.set_hub(hub))
    cg.add(hub.register_cover(var))

    addr = config[CONF_ADDRESS]
    cg.add(var.set_address(addr[0], addr[1], addr[2]))

    cg.add(var.set_channel(config[CONF_CHANNEL]))
