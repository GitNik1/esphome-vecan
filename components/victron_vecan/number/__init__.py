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

from .. import VictronVecan, require_bms_address, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"
CONF_DATA_TYPE = "data_type"
CONF_REGISTER = "register"
CONF_MULTIPLIER = "multiplier"
CONF_ADD = "add"
CONF_OFF_VALUE = "off_value"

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

# Writable settings from VE.Can-registers-public.pdf ("Battery Monitor settings",
# "Alarm settings", "Relay settings").
# type: (register, data_type, multiplier, min, max, step, unit[, add])
# min/max are UI limits; where the PDF gives a range it is used, otherwise a
# generous range. The BMS rejects invalid values (NACK) and the UI falls back.
# Set/clear pairs: the alarm/relay is disabled when both registers are 0.
_K = -273.15  # registers in 0.01 K, shown in °C


def _pair(name, set_reg, dtype, mult, lo, hi, step, unit, add=0.0):
    return {
        f"{name}_set": (set_reg, dtype, mult, lo, hi, step, unit, add),
        f"{name}_clear": (set_reg + 1, dtype, mult, lo, hi, step, unit, add),
    }


_V_RANGE = ("sn16", 0.01, 0, 100, 0.01, "V")
_SOC_RANGE = ("un16", 0.1, 0, 100, 0.1, "%")
# The register value 0 (= disabled) would be -273.15 °C: the minimum stands for it instead
_TEMP_RANGE = ("un16", 0.01, -41, 100, 1, "°C", _K)

PRESETS = {
    # Battery monitor settings
    "state_of_charge": (0x0FFF, "un16", 0.01, 0, 100, 0.1, "%"),          # PDF: 0.00-100.00 %
    "capacity": (0x1000, "un16", 1.0, 1, 65000, 1, "Ah"),
    "charged_voltage": (0x1001, "un16", 0.1, 0, 100, 0.1, "V"),
    "charged_current": (0x1002, "un16", 0.1, 0, 100, 0.1, "%"),          # tail current, % of capacity
    "charged_detection_time": (0x1003, "un16", 1.0, 0, 120, 1, "min"),
    "charge_efficiency": (0x1004, "un16", 1.0, 0, 100, 1, "%"),          # PDF: 0-100 %
    "peukert_coefficient": (0x1005, "un16", 0.01, 1.0, 1.5, 0.01, ""),   # PDF: 1.00-1.50
    "current_threshold": (0x1006, "un16", 0.01, 0, 10, 0.01, "A"),
    "average_time_to_go": (0x1007, "un16", 1.0, 0, 120, 1, "min"),
    # Lynx Smart BMS: 0x1008 = "discharge floor", 0x1009 = "low SoC warning" (VictronConnect)
    "low_soc": (0x1008, "un16", 0.1, 0, 100, 0.1, "%"),
    "low_soc_clear": (0x1009, "un16", 0.1, 0, 100, 0.1, "%"),
    # Alarm settings (0x0320-0x0329)
    **_pair("low_voltage_alarm", 0x0320, *_V_RANGE),
    **_pair("high_voltage_alarm", 0x0322, *_V_RANGE),
    **_pair("low_aux_voltage_alarm", 0x0324, *_V_RANGE),
    **_pair("high_aux_voltage_alarm", 0x0326, *_V_RANGE),
    **_pair("low_soc_alarm", 0x0328, *_SOC_RANGE),
    # Relay settings (0x100A/0x100B, 0x0350-0x035F)
    "relay_minimum_on_time": (0x100A, "un16", 1.0, 0, 500, 1, "min"),
    "relay_off_delay": (0x100B, "un16", 1.0, 0, 500, 1, "min"),
    **_pair("low_voltage_relay", 0x0350, *_V_RANGE),
    **_pair("high_voltage_relay", 0x0352, *_V_RANGE),
    **_pair("low_aux_voltage_relay", 0x0354, *_V_RANGE),
    **_pair("high_aux_voltage_relay", 0x0356, *_V_RANGE),
    **_pair("low_soc_relay", 0x0358, *_SOC_RANGE),
    **_pair("low_temperature_relay", 0x035A, *_TEMP_RANGE),
    **_pair("high_temperature_relay", 0x035C, *_TEMP_RANGE),
    **_pair("high_internal_temperature_relay", 0x035E, *_TEMP_RANGE),
    # Lynx Smart BMS DVCC settings (not in the public document; read by VictronConnect through a
    # GX, docs/VREG.md "Changing the SoC threshold"). Only soc_threshold was seen being written.
    "absorption_time": (0xEDF9, "un16", 0.01, 0, 24, 0.01, "h"),          # 200 = 2 h 0 min
    "repeated_absorption_interval": (0xEDF8, "un16", 0.01, 0, 365, 1, "d"),  # 3000 = 30 days
    "soc_threshold": (0x210B, "un16", 0.1, 0, 100, 1, "%"),             # 700 = 70 %
    # Number of parallel battery strings (used by the BMS to optimise the charge voltage); the GX
    # writes it as 4 bytes, so un32.
    "parallel_batteries": (0x0387, "un32", 1.0, 1, 20, 1, ""),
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
        reg, dtype, mult, lo, hi, step, unit, *rest = PRESETS[preset]
        config.setdefault(CONF_REGISTER, reg)
        config.setdefault(CONF_DATA_TYPE, dtype)
        config.setdefault(CONF_MULTIPLIER, mult)
        config.setdefault(CONF_MIN_VALUE, lo)
        config.setdefault(CONF_MAX_VALUE, hi)
        config.setdefault(CONF_STEP, step)
        config.setdefault(CONF_ADD, rest[0] if rest else 0.0)
        if rest and rest[0]:
            config.setdefault(CONF_OFF_VALUE, config[CONF_MIN_VALUE])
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
    if CONF_OFF_VALUE in config and not config[CONF_MIN_VALUE] <= config[CONF_OFF_VALUE] <= config[CONF_MAX_VALUE]:
        raise cv.Invalid("off_value must be between min_value and max_value")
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
            # added after the multiplier (e.g. -273.15 for 0.01 K registers shown in °C)
            cv.Optional(CONF_ADD, default=0.0): cv.float_,
            # shown and entered instead of the register value 0 (= disabled)
            cv.Optional(CONF_OFF_VALUE): cv.float_,
            cv.Required(CONF_MIN_VALUE): cv.float_,
            cv.Required(CONF_MAX_VALUE): cv.float_,
            cv.Required(CONF_STEP): cv.positive_float,
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
    _check_range,
)


FINAL_VALIDATE_SCHEMA = require_bms_address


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
    cg.add(var.set_add(config[CONF_ADD]))
    if CONF_OFF_VALUE in config:
        cg.add(var.set_off_value(config[CONF_OFF_VALUE]))
