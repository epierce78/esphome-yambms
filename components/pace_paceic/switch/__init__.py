# On/off pack settings, named like the JK BMS switches.
import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import CONF_ADDRESS, ENTITY_CATEGORY_CONFIG

from .. import CONF_PACE_PACEIC_ID, PACE_PACEIC_COMPONENT_SCHEMA, pace_paceic_ns

DEPENDENCIES = ["pace_paceic"]

PaceSwitch = pace_paceic_ns.class_("PaceSwitch", switch.Switch)

# key -> icon, order must match pace_paceic.h
SWITCHES = {
    "buzzer_alarm": "mdi:volume-high",
    "led_alarm": "mdi:led-on",
    "charge_current_limiter": "mdi:current-dc",
    "charge_current_limiter_low_gear": "mdi:speedometer-slow",
    "charging": "mdi:battery-charging-50",
    "discharging": "mdi:battery-charging-50",
}

CONFIG_SCHEMA = PACE_PACEIC_COMPONENT_SCHEMA.extend(
    {
        cv.Required(CONF_ADDRESS): cv.int_range(min=0, max=254),
        **{
            cv.Optional(key): switch.switch_schema(
                PaceSwitch, icon=icon, entity_category=ENTITY_CATEGORY_CONFIG
            )
            for key, icon in SWITCHES.items()
        },
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_PACE_PACEIC_ID])
    address = config[CONF_ADDRESS]
    for index, key in enumerate(SWITCHES):
        if key in config:
            var = await switch.new_switch(config[key])
            cg.add(var.init(hub, address, index))
