import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text
from esphome.const import CONF_TYPE

from .. import VictronVecan, require_bms_address, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"
CONF_DISTRIBUTOR = "distributor"
CONF_FUSE = "fuse"
DISTRIBUTORS = ["A", "B", "C", "D"]

VictronVecanFuseNameText = victron_vecan_ns.class_(
    "VictronVecanFuseNameText", text.Text, cg.Component
)

# Writable Lynx Smart BMS fuse name (0x2160 + 4 * distributor + fuse - 1). An empty name means
# "fuse not in use" in VictronConnect.
CONFIG_SCHEMA = (
    text.text_schema(
        VictronVecanFuseNameText,
        icon="mdi:fuse",
        entity_category="config",
        mode="TEXT",
    )
    .extend(
        {
            cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan),
            cv.Optional(CONF_TYPE, default="fuse_name"): cv.one_of("fuse_name", lower=True),
            cv.Required(CONF_DISTRIBUTOR): cv.one_of(*DISTRIBUTORS, upper=True),
            cv.Required(CONF_FUSE): cv.int_range(min=1, max=4),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


FINAL_VALIDATE_SCHEMA = require_bms_address


async def to_code(config):
    var = await text.new_text(config, min_length=0, max_length=32)
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    dist = DISTRIBUTORS.index(config[CONF_DISTRIBUTOR])
    cg.add(var.set_index(4 * dist + config[CONF_FUSE] - 1))
