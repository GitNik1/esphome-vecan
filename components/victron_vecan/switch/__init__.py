import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch

from .. import VictronVecan, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"
CONF_FORCE_REMOTE_MODE = "force_remote_mode"

VictronVecanRelaySwitch = victron_vecan_ns.class_(
    "VictronVecanRelaySwitch", switch.Switch, cg.Component
)

CONFIG_SCHEMA = (
    switch.switch_schema(
        VictronVecanRelaySwitch,
        icon="mdi:electric-switch",
        # Never switch the BMS relay on boot; the state is read back from the BMS.
        default_restore_mode="DISABLED",
    )
    .extend(
        {
            cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan),
            # Switch the relay mode (0x034F) to "remote control" before closing it
            cv.Optional(CONF_FORCE_REMOTE_MODE, default=True): cv.boolean,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = await switch.new_switch(config)
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_force_remote_mode(config[CONF_FORCE_REMOTE_MODE]))
