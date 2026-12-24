import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import CONF_ENTITY_CATEGORY, CONF_ICON, CONF_TYPE

from .. import VictronVecan, victron_vecan_ns

DEPENDENCIES = ["victron_vecan"]

CONF_VICTRON_VECAN_ID = "victron_vecan_id"

VictronVecanVregText = victron_vecan_ns.class_(
    "VictronVecanVregText", text_sensor.TextSensor, cg.Component
)
VregTextType = victron_vecan_ns.enum("VregTextType")

# type: (enum, default icon, entity_category)
TYPES = {
    "device_state": (VregTextType.TEXT_DEVICE_STATE, "mdi:state-machine", None),      # 0x0201
    "bms_error": (VregTextType.TEXT_BMS_ERROR, "mdi:alert-circle-outline", None),     # 0x2101
    "bms_state": (VregTextType.TEXT_BMS_STATE, "mdi:state-machine", None),            # 0x2102
    "device_mode": (VregTextType.TEXT_DEVICE_MODE, "mdi:power", None),                # 0x0200
    "firmware_version": (VregTextType.TEXT_FIRMWARE, "mdi:chip", "diagnostic"),        # 0x0102
    "serial_number": (VregTextType.TEXT_SERIAL, "mdi:barcode", "diagnostic"),          # 0x010A
    "product_id": (VregTextType.TEXT_PRODUCT_ID, "mdi:identifier", "diagnostic"),      # 0x0100
    "bms_alarms": (VregTextType.TEXT_BMS_ALARMS, "mdi:alert-outline", "diagnostic"),   # 0x2107, hex
    "error_history": (VregTextType.TEXT_ERROR_HISTORY, "mdi:history", "diagnostic"),   # 0x2110, 0x2115-0x2118
    "fuse_name": (VregTextType.TEXT_FUSE_NAME, "mdi:fuse", "diagnostic"),              # 0x2160-0x216F
}

CONF_INDEX = "index"
CONF_DISTRIBUTOR = "distributor"
CONF_FUSE = "fuse"
DISTRIBUTORS = ["A", "B", "C", "D"]


def _apply_type(config):
    if not isinstance(config, dict):
        raise cv.Invalid("expected a mapping")
    config = {**config}
    kind = str(config.get(CONF_TYPE, "device_state")).lower()
    if kind not in TYPES:
        raise cv.Invalid(f"Unknown type '{kind}', valid: {', '.join(TYPES)}")
    if kind == "error_history" and CONF_INDEX not in config:
        raise cv.Invalid("type: error_history needs 'index' (1 = newest ... 4 = oldest)")
    if kind != "error_history" and CONF_INDEX in config:
        raise cv.Invalid("'index' is only valid with type: error_history")
    is_fuse = kind == "fuse_name"
    if is_fuse and (CONF_DISTRIBUTOR not in config or CONF_FUSE not in config):
        raise cv.Invalid("type: fuse_name needs 'distributor' (A-D) and 'fuse' (1-4)")
    if not is_fuse and (CONF_DISTRIBUTOR in config or CONF_FUSE in config):
        raise cv.Invalid("'distributor' and 'fuse' are only valid with type: fuse_name")
    _, icon, category = TYPES[kind]
    config.setdefault(CONF_ICON, icon)
    if category:
        config.setdefault(CONF_ENTITY_CATEGORY, category)
    return config


CONFIG_SCHEMA = cv.All(
    _apply_type,
    text_sensor.text_sensor_schema(VictronVecanVregText)
    .extend(
        {
            cv.GenerateID(CONF_VICTRON_VECAN_ID): cv.use_id(VictronVecan),
            cv.Optional(CONF_TYPE, default="device_state"): cv.one_of(*TYPES, lower=True),
            cv.Optional(CONF_INDEX): cv.int_range(min=1, max=4),
            cv.Optional(CONF_DISTRIBUTOR): cv.one_of(*DISTRIBUTORS, upper=True),
            cv.Optional(CONF_FUSE): cv.int_range(min=1, max=4),
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
)


async def to_code(config):
    var = await text_sensor.new_text_sensor(config)
    await cg.register_component(var, config)
    parent = await cg.get_variable(config[CONF_VICTRON_VECAN_ID])
    cg.add(var.set_parent(parent))
    cg.add(var.set_type(TYPES[config[CONF_TYPE]][0]))
    if CONF_INDEX in config:
        cg.add(var.set_index(config[CONF_INDEX]))
    if CONF_FUSE in config:
        dist = DISTRIBUTORS.index(config[CONF_DISTRIBUTOR])
        cg.add(var.set_index(4 * dist + config[CONF_FUSE] - 1))
