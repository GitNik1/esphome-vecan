import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import CONF_TYPE

from .. import VictronVecan, require_bms_address, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"
CONF_FORCE_REMOTE_MODE = "force_remote_mode"

VictronVecanRelaySwitch = victron_vecan_ns.class_(
    "VictronVecanRelaySwitch", switch.Switch, cg.Component
)
VictronVecanVregSwitch = victron_vecan_ns.class_(
    "VictronVecanVregSwitch", switch.Switch, cg.Component
)

# On/off settings: type: (register, icon, entity_category[, bit mask])
# Without a mask: un8 0/1 registers (VE.Can-registers-public.pdf).
# With a mask: one bit of a bit field, written read-modify-write as un32.
VREG_SWITCHES = {
    "relay_invert": (0x034D, "mdi:swap-horizontal", "config"),
    "fuse_blown_alarm": (0x0330, "mdi:fuse-alert", "config"),
    "fuse_blown_relay": (0x0360, "mdi:fuse-alert", "config"),
    "identify": (0x010E, "mdi:lightbulb-on-outline", "config"),
    # Bluetooth mode (BMV HEX protocol: 0x0090, 0 = off, 1 = on). Written read-modify-write as un32
    # like the other Lynx settings. Switching it off locks VictronConnect out over Bluetooth; it can
    # be switched on again over VE.Can (this switch).
    "bluetooth": (0x0090, "mdi:bluetooth", "config", 0x01),
    # Lynx Smart BMS settings bit field 0x2103 (not in the public document; found by changing each
    # setting in VictronConnect and capturing the GX's write, docs/VREG.md "Settings bit field").
    "pre_alarm": (0x2103, "mdi:bell-alert-outline", "config", 0x01),
    "alarm_relay_continuous": (0x2103, "mdi:electric-switch", "config", 0x02),
    "discharge_limit_on_pre_alarm": (0x2103, "mdi:battery-arrow-down-outline", "config", 0x08),
    # Only change this when the batteries are connected to the other side of the BMS
    "current_direction_reversed": (0x2103, "mdi:swap-horizontal-bold", "config", 0x80),
}

_BASE = {cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan)}


def _vreg_switch_schema(icon, category):
    return (
        switch.switch_schema(
            VictronVecanVregSwitch,
            icon=icon,
            entity_category=category,
            # Never write a BMS setting on boot; the state is read back from the BMS.
            default_restore_mode="DISABLED",
        )
        .extend(_BASE)
        .extend(cv.COMPONENT_SCHEMA)
    )


CONFIG_SCHEMA = cv.typed_schema(
    {
        # Programmable relay, 0x034E (control) / 0x034F (mode)
        "relay": switch.switch_schema(
            VictronVecanRelaySwitch,
            icon="mdi:electric-switch",
            # Never switch the BMS relay on boot; the state is read back from the BMS.
            default_restore_mode="DISABLED",
        )
        .extend(_BASE)
        .extend(
            {
                # Switch the relay mode (0x034F) to "remote control" before closing it
                cv.Optional(CONF_FORCE_REMOTE_MODE, default=True): cv.boolean,
            }
        )
        .extend(cv.COMPONENT_SCHEMA),
        **{name: _vreg_switch_schema(v[1], v[2]) for name, v in VREG_SWITCHES.items()},
    },
    lower=True,
    default_type="relay",
)


FINAL_VALIDATE_SCHEMA = require_bms_address


async def to_code(config):
    var = await switch.new_switch(config)
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    if config[CONF_TYPE] == "relay":
        cg.add(var.set_force_remote_mode(config[CONF_FORCE_REMOTE_MODE]))
    else:
        preset = VREG_SWITCHES[config[CONF_TYPE]]
        cg.add(var.set_register(preset[0]))
        if len(preset) > 3:
            cg.add(var.set_mask(preset[3]))
