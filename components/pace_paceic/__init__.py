# PACE BMS "paceic" protocol version 0x25 over RS485 / RS232.
# The ESP32 is the only master on the bus and polls every configured pack address
# in turn (analog information 0x42, status information 0x44).
import esphome.codegen as cg
from esphome import pins
from esphome.components import uart
import esphome.config_validation as cv
from esphome.const import CONF_FLOW_CONTROL_PIN, CONF_ID

CODEOWNERS = ["@epierce78"]
DEPENDENCIES = ["uart"]
MULTI_CONF = True

CONF_PACE_PACEIC_ID = "pace_paceic_id"
CONF_REQUEST_THROTTLE = "request_throttle"
CONF_RESPONSE_TIMEOUT = "response_timeout"
CONF_PROTOCOL_VERSION = "protocol_version"

pace_paceic_ns = cg.esphome_ns.namespace("pace_paceic")
PacePaceicComponent = pace_paceic_ns.class_(
    "PacePaceicComponent", cg.PollingComponent, uart.UARTDevice
)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(PacePaceicComponent),
            cv.Optional(CONF_FLOW_CONTROL_PIN): pins.gpio_output_pin_schema,
            cv.Optional(CONF_PROTOCOL_VERSION, default=0x25): cv.hex_uint8_t,
            cv.Optional(
                CONF_REQUEST_THROTTLE, default="100ms"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(
                CONF_RESPONSE_TIMEOUT, default="1000ms"
            ): cv.positive_time_period_milliseconds,
        }
    )
    .extend(cv.polling_component_schema("5s"))
    .extend(uart.UART_DEVICE_SCHEMA)
)

PACE_PACEIC_COMPONENT_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_PACE_PACEIC_ID): cv.use_id(PacePaceicComponent),
    }
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    cg.add(var.set_protocol_version(config[CONF_PROTOCOL_VERSION]))
    cg.add(var.set_request_throttle(config[CONF_REQUEST_THROTTLE]))
    cg.add(var.set_response_timeout(config[CONF_RESPONSE_TIMEOUT]))
    if CONF_FLOW_CONTROL_PIN in config:
        pin = await cg.gpio_pin_expression(config[CONF_FLOW_CONTROL_PIN])
        cg.add(var.set_flow_control_pin(pin))
