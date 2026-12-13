import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import number
from esphome.const import (
    CONF_ENTITY_CATEGORY,
    CONF_ICON,
    CONF_MAX_VALUE,
    CONF_MIN_VALUE,
    CONF_STEP,
    CONF_TYPE,
    CONF_UNIT_OF_MEASUREMENT,
)

from .. import VictronVecan, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"
CONF_DATA_TYPE = "data_type"
CONF_REGISTER = "register"
CONF_MULTIPLIER = "multiplier"

VregDataType = victron_vecan_ns.enum("VregDataType")
DATA_TYPES = {
    "un8": VregDataType.VREG_UN8,
    "un16": VregDataType.VREG_UN16,
    "sn16": VregDataType.VREG_SN16,
    "un32": VregDataType.VREG_UN32,
    "sn32": VregDataType.VREG_SN32,
}

VictronVecanVregNumber = victron_vecan_ns.class_(
    "VictronVecanVregNumber", number.Number, cg.Component
)

# Writable battery settings from VE.Can-registers-public.pdf ("Battery settings").
# type: (register, data_type, multiplier, min, max, step, unit)
# min/max are UI limits; where the PDF gives a range it is used, otherwise a
# generous range. The BMS rejects invalid values (NACK) and the UI falls back.
PRESETS = {
    "state_of_charge": (0x0FFF, "un16", 0.01, 0, 100, 0.1, "%"),          # PDF: 0.00-100.00 %
    "capacity": (0x1000, "un16", 1.0, 1, 65000, 1, "Ah"),
    "charged_voltage": (0x1001, "un16", 0.1, 0, 100, 0.1, "V"),
    "charged_current": (0x1002, "un16", 0.1, 0, 100, 0.1, "%"),          # tail current, % of capacity
    "charged_detection_time": (0x1003, "un16", 1.0, 0, 120, 1, "min"),
    "charge_efficiency": (0x1004, "un16", 1.0, 0, 100, 1, "%"),          # PDF: 0-100 %
    "peukert_coefficient": (0x1005, "un16", 0.01, 1.0, 1.5, 0.01, ""),   # PDF: 1.00-1.50
    "current_threshold": (0x1006, "un16", 0.01, 0, 10, 0.01, "A"),
    "average_time_to_go": (0x1007, "un16", 1.0, 0, 120, 1, "min"),
    "low_soc": (0x1008, "un16", 0.1, 0, 100, 0.1, "%"),
    "low_soc_clear": (0x1009, "un16", 0.1, 0, 100, 0.1, "%"),
}


def _apply_preset(config):
    # Runs before schema validation so preset defaults are validated like user input.
    if not isinstance(config, dict):
        raise cv.Invalid("expected a mapping")
    has_type = CONF_TYPE in config
    has_reg = CONF_REGISTER in config
    if has_type == has_reg:
        raise cv.Invalid("Set exactly one of 'type' (preset) or 'register' (custom VREG)")
    config = {**config}
    if has_type:
        preset = str(config[CONF_TYPE]).lower()
        if preset not in PRESETS:
            raise cv.Invalid(f"Unknown type '{preset}', valid: {', '.join(PRESETS)}")
        reg, dtype, mult, lo, hi, step, unit = PRESETS[preset]
        config.setdefault(CONF_REGISTER, reg)
        config.setdefault(CONF_DATA_TYPE, dtype)
        config.setdefault(CONF_MULTIPLIER, mult)
        config.setdefault(CONF_MIN_VALUE, lo)
        config.setdefault(CONF_MAX_VALUE, hi)
        config.setdefault(CONF_STEP, step)
        if unit:
            config.setdefault(CONF_UNIT_OF_MEASUREMENT, unit)
    else:
        for key in (CONF_MIN_VALUE, CONF_MAX_VALUE, CONF_STEP):
            if key not in config:
                raise cv.Invalid(f"'{key}' is required for a custom register")
    return config


def _check_range(config):
    if config[CONF_MIN_VALUE] >= config[CONF_MAX_VALUE]:
        raise cv.Invalid("min_value must be smaller than max_value")
    return config


CONFIG_SCHEMA = cv.All(
    _apply_preset,
    number.number_schema(
        VictronVecanVregNumber,
        icon="mdi:tune-variant",
        entity_category="config",
    )
    .extend(
        {
            cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan),
            cv.Optional(CONF_TYPE): cv.one_of(*PRESETS, lower=True),
            cv.Optional(CONF_REGISTER): cv.hex_uint16_t,
            cv.Optional(CONF_DATA_TYPE, default="un16"): cv.one_of(*DATA_TYPES, lower=True),
            cv.Optional(CONF_MULTIPLIER, default=1.0): cv.float_,
            cv.Required(CONF_MIN_VALUE): cv.float_,
            cv.Required(CONF_MAX_VALUE): cv.float_,
            cv.Required(CONF_STEP): cv.positive_float,
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
    _check_range,
)


async def to_code(config):
    var = await number.new_number(
        config,
        min_value=config[CONF_MIN_VALUE],
        max_value=config[CONF_MAX_VALUE],
        step=config[CONF_STEP],
    )
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_register(config[CONF_REGISTER]))
    cg.add(var.set_data_type(DATA_TYPES[config[CONF_DATA_TYPE]]))
    cg.add(var.set_multiplier(config[CONF_MULTIPLIER]))
