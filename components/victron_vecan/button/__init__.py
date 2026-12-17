import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import button
from esphome.const import CONF_ENTITY_CATEGORY, CONF_ICON, CONF_TYPE

from .. import VictronVecan, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"

VictronVecanCommandButton = victron_vecan_ns.class_(
    "VictronVecanCommandButton", button.Button, cg.Component
)

# Commands without payload (VE.Can-registers-public.pdf): type: (register, icon)
COMMANDS = {
    "zero_current": (0x1029, "mdi:numeric-0-box-outline"),
    "synchronize": (0x102C, "mdi:battery-sync"),
    "clear_history": (0x1030, "mdi:history"),
    "acknowledge_alarm": (0x031F, "mdi:bell-check"),
    "restore_defaults": (0x0004, "mdi:restore-alert"),
}


def _apply_type(config):
    if not isinstance(config, dict):
        raise cv.Invalid("expected a mapping")
    if CONF_TYPE not in config:
        raise cv.Invalid(f"'type' is required, valid: {', '.join(COMMANDS)}")
    kind = str(config[CONF_TYPE]).lower()
    if kind not in COMMANDS:
        raise cv.Invalid(f"Unknown type '{kind}', valid: {', '.join(COMMANDS)}")
    config = {**config}
    config.setdefault(CONF_ICON, COMMANDS[kind][1])
    config.setdefault(CONF_ENTITY_CATEGORY, "config")
    return config


CONFIG_SCHEMA = cv.All(
    _apply_type,
    button.button_schema(VictronVecanCommandButton)
    .extend(
        {
            cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan),
            cv.Required(CONF_TYPE): cv.one_of(*COMMANDS, lower=True),
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
)


async def to_code(config):
    var = await button.new_button(config)
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_register(COMMANDS[config[CONF_TYPE]][0]))
