import logging

import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import canbus
# Aliased: the platform sub-packages victron_vecan.sensor / .text_sensor would
# otherwise shadow these names in this module once they are imported.
from esphome.components import sensor as sensor_
from esphome.components import binary_sensor as binary_sensor_
from esphome.components import text_sensor as text_sensor_
from esphome.const import (
    CONF_ID,
    DEVICE_CLASS_VOLTAGE,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_PROBLEM,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_VOLT,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_PERCENT,
    UNIT_MINUTE,
    ICON_BATTERY,
    ICON_THERMOMETER,
    ICON_FLASH,
)
from esphome.core import CORE

DEPENDENCIES = ["canbus"]
AUTO_LOAD = ["sensor", "binary_sensor", "text_sensor"]
MULTI_CONF = True  # one hub per battery

victron_vecan_ns = cg.esphome_ns.namespace("victron_vecan")
VictronVecan = victron_vecan_ns.class_("VictronVecan", cg.PollingComponent)

CONF_CANBUS_ID = "canbus_id"
CONF_VREG_POLL_INTERVAL = "vreg_poll_interval"
CONF_BMS_TIMEOUT = "bms_timeout"
CONF_VREG_TIMEOUT = "vreg_timeout"
CONF_ADDRESS = "address"
CONF_BMS_ADDRESS = "bms_address"
CONF_GROUP_REQUESTS = "group_requests"
CONF_DUMP_FRAMES = "dump_frames"

_LOGGER = logging.getLogger(__name__)

# PGN sensors
CONF_VOLTAGE = "voltage"
CONF_CURRENT = "current"
CONF_TEMPERATURE = "temperature"
CONF_STATE_OF_CHARGE = "state_of_charge"
CONF_TIME_TO_GO = "time_to_go"

# VREG sensors
CONF_SOC_VREG = "state_of_charge_vreg"
CONF_TTG_VREG = "time_to_go_vreg"
CONF_MIN_CELL_VOLTAGE = "min_cell_voltage"
CONF_MAX_CELL_VOLTAGE = "max_cell_voltage"

# VREG history sensors
CONF_CUMULATIVE_AH_DRAWN = "cumulative_ah_drawn"
CONF_HISTORY_MIN_VOLTAGE = "history_min_voltage"

# PGN binary sensors
CONF_CONTACTOR = "contactor"
CONF_ALARM = "alarm"
CONF_LOW_VOLTAGE_ALARM = "low_voltage_alarm"
CONF_HIGH_VOLTAGE_ALARM = "high_voltage_alarm"

# VREG binary sensors
CONF_ALLOW_CHARGE = "allow_charge"
CONF_ALLOW_DISCHARGE = "allow_discharge"

# Text sensor
CONF_PRODUCT_NAME = "product_name"

# Hub keys that the sensor platform covers too (kept working, but deprecated)
DEPRECATED_KEYS = {
    CONF_SOC_VREG: "state_of_charge",
    CONF_TTG_VREG: "time_to_go",
    CONF_CUMULATIVE_AH_DRAWN: "cumulative_ah_drawn",
    CONF_HISTORY_MIN_VOLTAGE: "min_voltage",
}
# Removed hub keys for VREG 0x0385 (live min/max cell voltage): the Lynx Smart BMS
# rejects the register (NACK 0x8001). Kept in the schema only for a clear error.
_REMOVED_CELL_KEY = (
    "removed: VREG 0x0385 is not supported by the Lynx Smart BMS. For other devices use "
    "'sensor: - platform: victron_vecan, register: 0x0385, multiplier: 0.01, value_offset: {}'"
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(VictronVecan),
        cv.Required(CONF_CANBUS_ID): cv.use_id(canbus.CanbusComponent),
        cv.Optional(CONF_VREG_POLL_INTERVAL, default="10s"): cv.update_interval,
        # Without BMS frames for this long, all values are set to unknown (0s = never)
        cv.Optional(CONF_BMS_TIMEOUT, default="30s"): cv.positive_time_period_milliseconds,
        # A register not received for this long although the BMS is online: value unknown (0s = never).
        # Default: three poll intervals, at least 60 s
        cv.Optional(CONF_VREG_TIMEOUT): cv.positive_time_period_milliseconds,
        # Own CAN address (claimed via ISO address claim, moves on conflicts)
        cv.Optional(CONF_ADDRESS, default=0x40): cv.int_range(min=0, max=253),
        # Fix the BMS address instead of auto-discovery (several batteries on one bus)
        cv.Optional(CONF_BMS_ADDRESS): cv.int_range(min=0, max=253),
        # Request neighbouring VREGs with one masked request (experimental)
        cv.Optional(CONF_GROUP_REQUESTS, default=False): cv.boolean,
        # Log every frame on the bus (tag victron_vecan.frame), e.g. to see what a GX requests
        cv.Optional(CONF_DUMP_FRAMES, default=False): cv.boolean,

        # PGN 127508 — Battery Status
        cv.Optional(CONF_VOLTAGE): sensor_.sensor_schema(
            unit_of_measurement=UNIT_VOLT,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_VOLTAGE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_CURRENT): sensor_.sensor_schema(
            unit_of_measurement=UNIT_AMPERE,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_CURRENT,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_TEMPERATURE): sensor_.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
            icon=ICON_THERMOMETER,
        ),

        # PGN 127506 — DC Detailed Status
        cv.Optional(CONF_STATE_OF_CHARGE): sensor_.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_BATTERY,
            state_class=STATE_CLASS_MEASUREMENT,
            icon=ICON_BATTERY,
        ),
        cv.Optional(CONF_TIME_TO_GO): sensor_.sensor_schema(
            unit_of_measurement=UNIT_MINUTE,
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:timer-outline",
        ),

        # VREG 0x0FFF / 0x0FFE — higher precision than PGN
        cv.Optional(CONF_SOC_VREG): sensor_.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_BATTERY,
            state_class=STATE_CLASS_MEASUREMENT,
            icon=ICON_BATTERY,
        ),
        cv.Optional(CONF_TTG_VREG): sensor_.sensor_schema(
            unit_of_measurement=UNIT_MINUTE,
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:timer-outline",
        ),

        cv.Optional(CONF_MIN_CELL_VOLTAGE): cv.invalid(_REMOVED_CELL_KEY.format(0)),
        cv.Optional(CONF_MAX_CELL_VOLTAGE): cv.invalid(_REMOVED_CELL_KEY.format(2)),

        # VREG 0x0305 / 0x0306 — history values
        cv.Optional(CONF_CUMULATIVE_AH_DRAWN): sensor_.sensor_schema(
            unit_of_measurement="Ah",
            accuracy_decimals=1,
            state_class=STATE_CLASS_TOTAL_INCREASING,
            icon="mdi:battery-arrow-down-outline",
        ),
        cv.Optional(CONF_HISTORY_MIN_VOLTAGE): sensor_.sensor_schema(
            unit_of_measurement=UNIT_VOLT,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_VOLTAGE,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:history",
        ),

        # PGN 127501 — Switch Bank
        cv.Optional(CONF_CONTACTOR): binary_sensor_.binary_sensor_schema(
            icon="mdi:electric-switch",
        ),
        cv.Optional(CONF_ALARM): binary_sensor_.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
        ),
        cv.Optional(CONF_LOW_VOLTAGE_ALARM): binary_sensor_.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
            icon="mdi:battery-alert-variant-outline",
        ),
        cv.Optional(CONF_HIGH_VOLTAGE_ALARM): binary_sensor_.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
            icon="mdi:battery-alert",
        ),

        # VREG 0x2100 (BMS flags) bit 25 / bit 26
        cv.Optional(CONF_ALLOW_CHARGE): binary_sensor_.binary_sensor_schema(
            icon="mdi:battery-charging",
        ),
        cv.Optional(CONF_ALLOW_DISCHARGE): binary_sensor_.binary_sensor_schema(
            icon="mdi:battery-arrow-down",
        ),

        # PGN 126996
        cv.Optional(CONF_PRODUCT_NAME): text_sensor_.text_sensor_schema(
            icon="mdi:information-outline",
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


def _final_validate(config):
    # Several hubs on one bus: each needs its own BMS and its own CAN address
    hubs = [
        hub
        for hub in fv.full_config.get()["victron_vecan"]
        if hub[CONF_CANBUS_ID] == config[CONF_CANBUS_ID]
    ]
    if len(hubs) < 2:
        return config
    if CONF_BMS_ADDRESS not in config:
        raise cv.Invalid(f"'{CONF_BMS_ADDRESS}' is required with several victron_vecan hubs on one bus")
    for key in (CONF_BMS_ADDRESS, CONF_ADDRESS):
        if sum(hub.get(key) == config[key] for hub in hubs) > 1:
            raise cv.Invalid(f"'{key}' must be different for each victron_vecan hub on one bus", [key])
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


def require_bms_address(config):
    """Final validation of the platforms that write to the BMS (number, select, switch, button, text)."""
    for hub in fv.full_config.get()["victron_vecan"]:
        if hub[CONF_ID] == config["victron_vecan_id"] and CONF_BMS_ADDRESS not in hub:
            raise cv.Invalid(
                f"'{CONF_BMS_ADDRESS}' must be set in the victron_vecan hub to write to the BMS, so that no "
                "other device on the bus is changed. The address is in the log: \"Discovered BMS at CAN "
                "address 0x..\" (the tested Lynx Smart BMS has 0x29)"
            )
    return config


def _vreg_timeout_ms(config):
    if CONF_VREG_TIMEOUT in config:
        return config[CONF_VREG_TIMEOUT].total_milliseconds
    interval = config[CONF_VREG_POLL_INTERVAL].total_milliseconds
    timeout = max(60000, 3 * interval)
    return timeout if timeout < 2**31 else 0  # update_interval: never


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    can = await cg.get_variable(config[CONF_CANBUS_ID])
    cg.add(var.set_canbus(can))

    if CONF_VREG_POLL_INTERVAL in config:
        cg.add(var.set_vreg_poll_interval(config[CONF_VREG_POLL_INTERVAL]))

    cg.add(var.set_bms_timeout(config[CONF_BMS_TIMEOUT]))
    cg.add(var.set_vreg_timeout(_vreg_timeout_ms(config)))
    cg.add(var.set_address(config[CONF_ADDRESS]))
    for hub in CORE.config["victron_vecan"]:
        if hub[CONF_ID] != config[CONF_ID] and hub[CONF_CANBUS_ID] == config[CONF_CANBUS_ID]:
            cg.add(var.reserve_address(hub[CONF_ADDRESS]))
    cg.add(var.set_group_requests(config[CONF_GROUP_REQUESTS]))
    cg.add(var.set_dump_frames(config[CONF_DUMP_FRAMES]))
    if CONF_BMS_ADDRESS in config:
        cg.add(var.set_bms_address(config[CONF_BMS_ADDRESS]))

    for key, preset in DEPRECATED_KEYS.items():
        if key in config:
            _LOGGER.warning(
                "victron_vecan: '%s' in the hub is deprecated, use "
                "'sensor: - platform: victron_vecan, type: %s' instead",
                key,
                preset,
            )

    sensor_map = [
        (CONF_VOLTAGE,          "set_voltage_sensor"),
        (CONF_CURRENT,          "set_current_sensor"),
        (CONF_TEMPERATURE,      "set_temperature_sensor"),
        (CONF_STATE_OF_CHARGE,  "set_soc_sensor"),
        (CONF_TIME_TO_GO,       "set_time_to_go_sensor"),
        (CONF_SOC_VREG,         "set_soc_vreg_sensor"),
        (CONF_TTG_VREG,         "set_time_to_go_vreg_sensor"),
        (CONF_CUMULATIVE_AH_DRAWN, "set_cumulative_ah_drawn_sensor"),
        (CONF_HISTORY_MIN_VOLTAGE, "set_history_min_voltage_sensor"),
    ]
    for conf_key, setter in sensor_map:
        if conf_key in config:
            sens = await sensor_.new_sensor(config[conf_key])
            cg.add(getattr(var, setter)(sens))

    binary_map = [
        (CONF_CONTACTOR,          "set_contactor_sensor"),
        (CONF_ALARM,              "set_alarm_sensor"),
        (CONF_LOW_VOLTAGE_ALARM,  "set_low_voltage_sensor"),
        (CONF_HIGH_VOLTAGE_ALARM, "set_high_voltage_sensor"),
        (CONF_ALLOW_CHARGE,       "set_allow_charge_sensor"),
        (CONF_ALLOW_DISCHARGE,    "set_allow_discharge_sensor"),
    ]
    for conf_key, setter in binary_map:
        if conf_key in config:
            sens = await binary_sensor_.new_binary_sensor(config[conf_key])
            cg.add(getattr(var, setter)(sens))

    if CONF_PRODUCT_NAME in config:
        sens = await text_sensor_.new_text_sensor(config[CONF_PRODUCT_NAME])
        cg.add(var.set_product_name_sensor(sens))
