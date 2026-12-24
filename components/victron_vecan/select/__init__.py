import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import select
from esphome.const import CONF_OPTIONS, CONF_TYPE

from .. import VictronVecan, require_bms_address, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"
CONF_REGISTER = "register"
CONF_WRITE_LENGTH = "write_length"

VictronVecanVregSelect = victron_vecan_ns.class_(
    "VictronVecanVregSelect", select.Select, cg.Component
)

# enum registers: type: (register, {value: label}[, write length in bytes, default 1])
PRESETS = {
    "relay_mode": (0x034F, {
        0: "Alarm",
        1: "Charger",
        2: "Remote",
        3: "Always Open",
        4: "Inverter Normal Operation",
        5: "Battery Low",
        6: "Fan Active",
        7: "Indicator",
    }),
    # Lynx Smart BMS relay mode (not in the public document; 0x034F does not exist on the Lynx).
    # Found by changing it in VictronConnect: the GX writes 0x2104 with 4 bytes. "Indicator lamp" = 2
    # and "Alarm relay" = 0 were captured, "Alternator ATC" = 1 follows from the order (not seen).
    "lynx_relay_mode": (0x2104, {
        0: "Alarm relay",
        1: "Alternator ATC",
        2: "Indicator lamp",
    }, 4),
}


def _apply_preset(config):
    if not isinstance(config, dict):
        raise cv.Invalid("expected a mapping")
    has_type = CONF_TYPE in config
    has_reg = CONF_REGISTER in config
    if has_type == has_reg:
        raise cv.Invalid("Set exactly one of 'type' (preset) or 'register' + 'options' (custom)")
    config = {**config}
    if has_type:
        preset = str(config[CONF_TYPE]).lower()
        if preset not in PRESETS:
            raise cv.Invalid(f"Unknown type '{preset}', valid: {', '.join(PRESETS)}")
        reg, options, *rest = PRESETS[preset]
        config.setdefault(CONF_REGISTER, reg)
        config.setdefault(CONF_OPTIONS, options)
        config.setdefault(CONF_WRITE_LENGTH, rest[0] if rest else 1)
    elif CONF_OPTIONS not in config:
        raise cv.Invalid("'options' (value: label) is required for a custom register")
    return config


def _check_options(value):
    value = cv.Schema({cv.int_range(min=0, max=254): cv.string_strict})(value)
    if not value:
        raise cv.Invalid("at least one option is required")
    if len(set(value.values())) != len(value):
        raise cv.Invalid("option labels must be unique")
    return value


CONFIG_SCHEMA = cv.All(
    _apply_preset,
    select.select_schema(
        VictronVecanVregSelect,
        icon="mdi:format-list-bulleted",
        entity_category="config",
    )
    .extend(
        {
            cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan),
            cv.Optional(CONF_TYPE): cv.one_of(*PRESETS, lower=True),
            cv.Optional(CONF_REGISTER): cv.hex_uint16_t,
            # un8 register value -> label shown in the UI
            cv.Required(CONF_OPTIONS): _check_options,
            # bytes written (the value is little endian, padded with 0); some registers expect 4
            cv.Optional(CONF_WRITE_LENGTH, default=1): cv.one_of(1, 2, 4, int=True),
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
)


FINAL_VALIDATE_SCHEMA = require_bms_address


async def to_code(config):
    options = config[CONF_OPTIONS]
    values = sorted(options)
    var = await select.new_select(config, options=[options[v] for v in values])
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_register(config[CONF_REGISTER]))
    cg.add(var.set_values(values))
    cg.add(var.set_write_length(config[CONF_WRITE_LENGTH]))
