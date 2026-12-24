import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor
from esphome.const import CONF_DEVICE_CLASS, CONF_TYPE

from .. import VictronVecan, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"
CONF_REGISTER = "register"
CONF_BIT = "bit"
CONF_WIDTH = "width"
CONF_ON_VALUE = "on_value"
CONF_ANY_FIELD = "any_field"

VictronVecanVregBit = victron_vecan_ns.class_(
    "VictronVecanVregBit", binary_sensor.BinarySensor, cg.Component
)

_PROBLEM = {CONF_DEVICE_CLASS: "problem"}

# type: (register, bit, {defaults})
# 0x2100 bits 25/26: victronenergy/venus#357,
# verified on a Lynx Smart BMS (same as the hub's allow_charge/allow_discharge).
# Lynx Smart BMS presets (registers not in the public document, docs/VREG.md "Low SoC alarm"):
#   0x2100 bit 21 is set while the low SoC warning is active (test 2026-12-17);
#   0x2107 holds 2-bit alarm fields, 01 = OK, 10 = active (fields 5 and 6 went active together
#   with the low SoC warning, which of them is which is not known yet);
#   0x2152 holds the fuse states of distributor A, 2 bits per fuse: 10 = in use/OK,
#   01 = not in use, 11 = presumably blown (not seen yet).
PRESETS = {
    "allowed_to_charge": (0x2100, 25, {}),
    "allowed_to_discharge": (0x2100, 26, {}),
    "low_soc_warning": (0x2100, 21, _PROBLEM),
    "lynx_any_alarm": (0x2107, 0, {**_PROBLEM, CONF_WIDTH: 2, CONF_ON_VALUE: 2, CONF_ANY_FIELD: True}),
    "lynx_alarm_field_5": (0x2107, 10, {**_PROBLEM, CONF_WIDTH: 2, CONF_ON_VALUE: 2}),
    "lynx_alarm_field_6": (0x2107, 12, {**_PROBLEM, CONF_WIDTH: 2, CONF_ON_VALUE: 2}),
    **{
        f"fuse_a{n}_in_use": (0x2152, 2 * (n - 1) + 1, {})  # high bit of the field: 10 or 11
        for n in range(1, 5)
    },
    **{
        f"fuse_a{n}_blown": (0x2152, 2 * (n - 1), {**_PROBLEM, CONF_WIDTH: 2, CONF_ON_VALUE: 3})
        for n in range(1, 5)
    },
}


def _apply_preset(config):
    if not isinstance(config, dict):
        raise cv.Invalid("expected a mapping")
    has_type = CONF_TYPE in config
    has_reg = CONF_REGISTER in config
    if has_type == has_reg:
        raise cv.Invalid("Set exactly one of 'type' (preset) or 'register' + 'bit' (custom)")
    config = {**config}
    if has_type:
        preset = str(config[CONF_TYPE]).lower()
        if preset not in PRESETS:
            raise cv.Invalid(f"Unknown type '{preset}', valid: {', '.join(PRESETS)}")
        reg, bit, defaults = PRESETS[preset]
        config = {**defaults, **config}
        config.setdefault(CONF_REGISTER, reg)
        config.setdefault(CONF_BIT, bit)
    elif CONF_BIT not in config:
        raise cv.Invalid("'bit' is required for a custom register")
    return config


CONFIG_SCHEMA = cv.All(
    _apply_preset,
    binary_sensor.binary_sensor_schema(VictronVecanVregBit)
    .extend(
        {
            cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan),
            cv.Optional(CONF_TYPE): cv.one_of(*PRESETS, lower=True),
            cv.Optional(CONF_REGISTER): cv.hex_uint16_t,
            # bit of the register's 32-bit data (bytes 4-7 of the frame); with width > 1 the
            # lowest bit of the field
            cv.Optional(CONF_BIT): cv.int_range(min=0, max=31),
            # field width in bits; the sensor is on when the field equals on_value
            cv.Optional(CONF_WIDTH, default=1): cv.int_range(min=1, max=8),
            cv.Optional(CONF_ON_VALUE, default=1): cv.int_range(min=0, max=255),
            # on when ANY field of this width (starting at bit) equals on_value
            cv.Optional(CONF_ANY_FIELD, default=False): cv.boolean,
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
)


async def to_code(config):
    var = await binary_sensor.new_binary_sensor(config)
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_register(config[CONF_REGISTER]))
    cg.add(var.set_bit(config[CONF_BIT]))
    cg.add(var.set_field(config[CONF_WIDTH], config[CONF_ON_VALUE], config[CONF_ANY_FIELD]))
