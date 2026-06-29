import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import canbus, sensor, binary_sensor, text_sensor
from esphome.const import (
    CONF_ID,
    DEVICE_CLASS_VOLTAGE,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_PROBLEM,
    STATE_CLASS_MEASUREMENT,
    UNIT_VOLT,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_PERCENT,
    UNIT_MINUTE,
    ICON_FLASH,
    ICON_THERMOMETER,
    ICON_BATTERY,
)

DEPENDENCIES = ["canbus"]
AUTO_LOAD = ["sensor", "binary_sensor", "text_sensor"]

victron_vecan_ns = cg.esphome_ns.namespace("victron_vecan")
VictronVecan = victron_vecan_ns.class_("VictronVecan", cg.Component)

CONF_CANBUS_ID = "canbus_id"
CONF_VOLTAGE = "voltage"
CONF_CURRENT = "current"
CONF_TEMPERATURE = "temperature"
CONF_STATE_OF_CHARGE = "state_of_charge"
CONF_TIME_TO_GO = "time_to_go"
CONF_CONTACTOR = "contactor"
CONF_ALARM = "alarm"
CONF_LOW_VOLTAGE_ALARM = "low_voltage_alarm"
CONF_HIGH_VOLTAGE_ALARM = "high_voltage_alarm"
CONF_PRODUCT_NAME = "product_name"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(VictronVecan),
        cv.Required(CONF_CANBUS_ID): cv.use_id(canbus.Canbus),
        cv.Optional(CONF_VOLTAGE): sensor.sensor_schema(
            unit_of_measurement=UNIT_VOLT,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_VOLTAGE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_CURRENT): sensor.sensor_schema(
            unit_of_measurement=UNIT_AMPERE,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_CURRENT,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
            icon=ICON_THERMOMETER,
        ),
        cv.Optional(CONF_STATE_OF_CHARGE): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_BATTERY,
            state_class=STATE_CLASS_MEASUREMENT,
            icon=ICON_BATTERY,
        ),
        cv.Optional(CONF_TIME_TO_GO): sensor.sensor_schema(
            unit_of_measurement=UNIT_MINUTE,
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:timer-outline",
        ),
        cv.Optional(CONF_CONTACTOR): binary_sensor.binary_sensor_schema(
            icon="mdi:electric-switch",
        ),
        cv.Optional(CONF_ALARM): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
        ),
        cv.Optional(CONF_LOW_VOLTAGE_ALARM): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
            icon="mdi:battery-alert-variant-outline",
        ),
        cv.Optional(CONF_HIGH_VOLTAGE_ALARM): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
            icon="mdi:battery-alert",
        ),
        cv.Optional(CONF_PRODUCT_NAME): text_sensor.text_sensor_schema(
            icon="mdi:information-outline",
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    can = await cg.get_variable(config[CONF_CANBUS_ID])
    cg.add(var.set_canbus(can))

    if CONF_VOLTAGE in config:
        sens = await sensor.new_sensor(config[CONF_VOLTAGE])
        cg.add(var.set_voltage_sensor(sens))
    if CONF_CURRENT in config:
        sens = await sensor.new_sensor(config[CONF_CURRENT])
        cg.add(var.set_current_sensor(sens))
    if CONF_TEMPERATURE in config:
        sens = await sensor.new_sensor(config[CONF_TEMPERATURE])
        cg.add(var.set_temperature_sensor(sens))
    if CONF_STATE_OF_CHARGE in config:
        sens = await sensor.new_sensor(config[CONF_STATE_OF_CHARGE])
        cg.add(var.set_soc_sensor(sens))
    if CONF_TIME_TO_GO in config:
        sens = await sensor.new_sensor(config[CONF_TIME_TO_GO])
        cg.add(var.set_time_to_go_sensor(sens))
    if CONF_CONTACTOR in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_CONTACTOR])
        cg.add(var.set_contactor_sensor(sens))
    if CONF_ALARM in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_ALARM])
        cg.add(var.set_alarm_sensor(sens))
    if CONF_LOW_VOLTAGE_ALARM in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_LOW_VOLTAGE_ALARM])
        cg.add(var.set_low_voltage_sensor(sens))
    if CONF_HIGH_VOLTAGE_ALARM in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_HIGH_VOLTAGE_ALARM])
        cg.add(var.set_high_voltage_sensor(sens))
    if CONF_PRODUCT_NAME in config:
        sens = await text_sensor.new_text_sensor(config[CONF_PRODUCT_NAME])
        cg.add(var.set_product_name_sensor(sens))
