import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import (
    CONF_ACCURACY_DECIMALS,
    CONF_DEVICE_CLASS,
    CONF_ICON,
    CONF_STATE_CLASS,
    CONF_TYPE,
    CONF_UNIT_OF_MEASUREMENT,
)

from .. import VictronVecan, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"
CONF_DATA_TYPE = "data_type"
CONF_REGISTER = "register"
CONF_MULTIPLIER = "multiplier"
CONF_VALUE_OFFSET = "value_offset"

VregDataType = victron_vecan_ns.enum("VregDataType")
DATA_TYPES = {
    "un8": VregDataType.VREG_UN8,
    "un16": VregDataType.VREG_UN16,
    "sn16": VregDataType.VREG_SN16,
    "un32": VregDataType.VREG_UN32,
    "sn32": VregDataType.VREG_SN32,
}

VictronVecanVregSensor = victron_vecan_ns.class_(
    "VictronVecanVregSensor", sensor.Sensor, cg.Component
)

# Presets from VE.Can-registers-public.pdf:
# type: (register, data_type, multiplier, {sensor defaults}[, value_offset])
_AH = {CONF_UNIT_OF_MEASUREMENT: "Ah", CONF_ACCURACY_DECIMALS: 1, CONF_STATE_CLASS: "measurement"}
_V = {CONF_UNIT_OF_MEASUREMENT: "V", CONF_ACCURACY_DECIMALS: 2, CONF_DEVICE_CLASS: "voltage",
      CONF_STATE_CLASS: "measurement"}
_COUNT = {CONF_ACCURACY_DECIMALS: 0, CONF_STATE_CLASS: "total_increasing", CONF_ICON: "mdi:counter"}
_KWH = {CONF_UNIT_OF_MEASUREMENT: "kWh", CONF_ACCURACY_DECIMALS: 2, CONF_DEVICE_CLASS: "energy",
        CONF_STATE_CLASS: "total_increasing"}
_CODE = {CONF_ACCURACY_DECIMALS: 0, CONF_ICON: "mdi:information-outline"}
_A = {CONF_UNIT_OF_MEASUREMENT: "A", CONF_ACCURACY_DECIMALS: 1, CONF_DEVICE_CLASS: "current",
      CONF_STATE_CLASS: "measurement"}
_MIN = {CONF_UNIT_OF_MEASUREMENT: "min", CONF_ACCURACY_DECIMALS: 0, CONF_STATE_CLASS: "measurement",
        CONF_ICON: "mdi:timer-outline"}

PRESETS = {
    # Battery monitor values
    "state_of_charge": (0x0FFF, "un16", 0.01,
                        {CONF_UNIT_OF_MEASUREMENT: "%", CONF_ACCURACY_DECIMALS: 2,
                         CONF_DEVICE_CLASS: "battery", CONF_STATE_CLASS: "measurement"}),
    "time_to_go": (0x0FFE, "un16", 1.0, _MIN),
    # Live min/max cell voltage, both in one register (not answered by the Lynx Smart BMS in tests)
    "min_cell_voltage": (0x0385, "un16", 0.01, _V, 0),
    "max_cell_voltage": (0x0385, "un16", 0.01, _V, 2),
    # History values (new), 0x0300..0x0311
    "deepest_discharge": (0x0300, "sn32", 0.1, _AH),
    "last_discharge": (0x0301, "sn32", 0.1, _AH),
    "average_discharge": (0x0302, "sn32", 0.1, _AH),
    "charge_cycles": (0x0303, "sn32", 1.0, _COUNT),
    "full_discharges": (0x0304, "sn32", 1.0, _COUNT),
    "cumulative_ah_drawn": (0x0305, "sn32", 0.1, {**_AH, CONF_STATE_CLASS: "total_increasing"}),
    "min_voltage": (0x0306, "sn32", 0.01, _V),
    "max_voltage": (0x0307, "sn32", 0.01, _V),
    "seconds_since_full_charge": (0x0308, "sn32", 1.0,
                                  {CONF_UNIT_OF_MEASUREMENT: "s", CONF_ACCURACY_DECIMALS: 0,
                                   CONF_DEVICE_CLASS: "duration", CONF_STATE_CLASS: "measurement"}),
    "synchronizations": (0x0309, "sn32", 1.0, _COUNT),
    "low_voltage_alarms": (0x030A, "sn32", 1.0, _COUNT),
    "high_voltage_alarms": (0x030B, "sn32", 1.0, _COUNT),
    "discharged_energy": (0x0310, "un32", 0.01, _KWH),
    "charged_energy": (0x0311, "un32", 0.01, _KWH),
    # Battery settings
    "capacity": (0x1000, "un16", 1.0, {CONF_UNIT_OF_MEASUREMENT: "Ah", CONF_ACCURACY_DECIMALS: 0,
                                       CONF_ICON: "mdi:battery-high"}),
    "charged_voltage": (0x1001, "un16", 0.1, _V),
    # DVCC limits of a BMS (CVL/CCL/DVL/DCL). Not in the public document: a Lynx Smart BMS
    # broadcasts them about every 5 s, verified against what a GX passes on to a Multiplus
    # (docs/VREG.md). E.g. as inputs for esphome-vebus "dvcc" without a GX.
    "charge_voltage_limit": (0x0390, "un16", 0.01, {**_V, CONF_ICON: "mdi:battery-arrow-up"}),
    "charge_current_limit": (0x0391, "un16", 0.1, {**_A, CONF_ICON: "mdi:battery-arrow-up"}),
    "discharge_voltage_limit": (0x0392, "un16", 0.01, {**_V, CONF_ICON: "mdi:battery-arrow-down"}),
    "discharge_current_limit": (0x0393, "un16", 0.1, {**_A, CONF_ICON: "mdi:battery-arrow-down"}),
    # Raw codes (meaning not public except device_state, see text_sensor)
    "device_state": (0x0201, "un8", 1.0, _CODE),
    "bms_error": (0x2101, "un8", 1.0, _CODE),
    "bms_state": (0x2102, "un8", 1.0, _CODE),
}


def _apply_preset(config):
    # Runs on the raw config BEFORE schema validation, so preset defaults
    # (unit, device_class, state_class, ...) are validated like user input.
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
        reg, dtype, mult, defaults, *rest = PRESETS[preset]
        config = {**defaults, **config}
        config.setdefault(CONF_REGISTER, reg)
        config.setdefault(CONF_DATA_TYPE, dtype)
        config.setdefault(CONF_MULTIPLIER, mult)
        config.setdefault(CONF_VALUE_OFFSET, rest[0] if rest else 0)
    return config


CONFIG_SCHEMA = cv.All(
    _apply_preset,
    sensor.sensor_schema(VictronVecanVregSensor)
    .extend(
        {
            cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan),
            cv.Optional(CONF_TYPE): cv.one_of(*PRESETS, lower=True),
            cv.Optional(CONF_REGISTER): cv.hex_uint16_t,
            cv.Optional(CONF_DATA_TYPE, default="un16"): cv.one_of(*DATA_TYPES, lower=True),
            cv.Optional(CONF_MULTIPLIER, default=1.0): cv.float_,
            # byte offset of the value inside the register data (multi-field registers)
            cv.Optional(CONF_VALUE_OFFSET, default=0): cv.int_range(min=0, max=214),
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
)


async def to_code(config):
    var = await sensor.new_sensor(config)
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_register(config[CONF_REGISTER]))
    cg.add(var.set_data_type(DATA_TYPES[config[CONF_DATA_TYPE]]))
    cg.add(var.set_multiplier(config[CONF_MULTIPLIER]))
    cg.add(var.set_value_offset(config[CONF_VALUE_OFFSET]))
