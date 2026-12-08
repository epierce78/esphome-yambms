import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ADDRESS,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLTAGE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_PERCENT,
    UNIT_VOLT,
    UNIT_WATT,
)

from .. import CONF_PACE_PACEIC_ID, PACE_PACEIC_COMPONENT_SCHEMA
from ..settings import SETTINGS

DEPENDENCIES = ["pace_paceic"]

UNIT_AMPERE_HOURS = "Ah"
MAX_CELLS = 16
MAX_TEMPS = 6


def _voltage(decimals):
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_VOLT,
        accuracy_decimals=decimals,
        device_class=DEVICE_CLASS_VOLTAGE,
        state_class=STATE_CLASS_MEASUREMENT,
    )


def _capacity():
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_AMPERE_HOURS,
        accuracy_decimals=2,
        state_class=STATE_CLASS_MEASUREMENT,
        icon="mdi:battery-50",
    )


def _number(icon="mdi:numeric"):
    return sensor.sensor_schema(accuracy_decimals=0, icon=icon)


def _flags():
    return sensor.sensor_schema(
        accuracy_decimals=0,
        icon="mdi:flag",
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    )


# key -> (index in PaceSensorType, schema), order must match pace_paceic.h
SENSORS = {
    "total_voltage": _voltage(2),
    "current": sensor.sensor_schema(
        unit_of_measurement=UNIT_AMPERE,
        accuracy_decimals=2,
        device_class=DEVICE_CLASS_CURRENT,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "power": sensor.sensor_schema(
        unit_of_measurement=UNIT_WATT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_POWER,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "remaining_capacity": _capacity(),
    "full_capacity": _capacity(),
    "design_capacity": _capacity(),
    "state_of_charge": sensor.sensor_schema(
        unit_of_measurement=UNIT_PERCENT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_BATTERY,
        state_class=STATE_CLASS_MEASUREMENT,
    ),
    "state_of_health": sensor.sensor_schema(
        unit_of_measurement=UNIT_PERCENT,
        accuracy_decimals=0,
        state_class=STATE_CLASS_MEASUREMENT,
        icon="mdi:heart-pulse",
    ),
    "cycle_count": sensor.sensor_schema(
        accuracy_decimals=0,
        state_class=STATE_CLASS_TOTAL_INCREASING,
        icon="mdi:counter",
    ),
    "cell_count": _number(),
    "min_cell_voltage": _voltage(3),
    "max_cell_voltage": _voltage(3),
    "min_voltage_cell": _number(),
    "max_voltage_cell": _number(),
    "average_cell_voltage": _voltage(3),
    "delta_cell_voltage": _voltage(3),
    "protection_status_1": _flags(),
    "protection_status_2": _flags(),
    "system_status": _flags(),
    "configuration_status": _flags(),
    "fault_status": _flags(),
    "balancing_status": _flags(),
    "warning_status_1": _flags(),
    "warning_status_2": _flags(),
}
for i in range(1, MAX_CELLS + 1):
    SENSORS[f"cell_voltage_{i}"] = _voltage(3)
for i in range(1, MAX_TEMPS + 1):
    SENSORS[f"temperature_{i}"] = sensor.sensor_schema(
        unit_of_measurement=UNIT_CELSIUS,
        accuracy_decimals=1,
        device_class=DEVICE_CLASS_TEMPERATURE,
        state_class=STATE_CLASS_MEASUREMENT,
    )

# Pack settings, read only, order must match pace_paceic_settings.h
for key, unit, decimals, device_class, *_ in SETTINGS:
    extra = {"device_class": device_class} if device_class else {}
    SENSORS[key] = sensor.sensor_schema(
        unit_of_measurement=unit,
        accuracy_decimals=decimals,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        icon="mdi:cog",
        **extra,
    )

CONFIG_SCHEMA = PACE_PACEIC_COMPONENT_SCHEMA.extend(
    {
        cv.Required(CONF_ADDRESS): cv.int_range(min=0, max=254),
        **{cv.Optional(key): schema for key, schema in SENSORS.items()},
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_PACE_PACEIC_ID])
    address = config[CONF_ADDRESS]
    for index, key in enumerate(SENSORS):
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(hub.add_sensor(address, index, sens))
