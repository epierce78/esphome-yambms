# Writable pack settings ("Parameter Setting" page of PbmsTools).
# Each value is read from the pack, a change is written back and read again.
import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import CONF_ADDRESS, ENTITY_CATEGORY_CONFIG

from .. import CONF_PACE_PACEIC_ID, PACE_PACEIC_COMPONENT_SCHEMA, pace_paceic_ns
from ..settings import SETTINGS

DEPENDENCIES = ["pace_paceic"]

PaceNumber = pace_paceic_ns.class_("PaceNumber", number.Number)


def _schema(unit, device_class):
    extra = {"device_class": device_class} if device_class else {}
    return number.number_schema(
        PaceNumber,
        unit_of_measurement=unit,
        entity_category=ENTITY_CATEGORY_CONFIG,
        icon="mdi:cog",
        **extra,
    )


CONFIG_SCHEMA = PACE_PACEIC_COMPONENT_SCHEMA.extend(
    {
        cv.Required(CONF_ADDRESS): cv.int_range(min=0, max=254),
        **{
            cv.Optional(key): _schema(unit, device_class)
            for key, unit, _, device_class, *_ in SETTINGS
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_PACE_PACEIC_ID])
    address = config[CONF_ADDRESS]
    for index, (key, _, _, _, min_value, max_value, step) in enumerate(SETTINGS):
        if key not in config:
            continue
        var = await number.new_number(
            config[key], min_value=min_value, max_value=max_value, step=step
        )
        cg.add(var.init(hub, address, index))
