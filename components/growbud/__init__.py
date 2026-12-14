import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.const import CONF_ID


growbud_ns = cg.esphome_ns.namespace("growbud")
GrowBudComponent = growbud_ns.class_("GrowBudComponent", cg.Component)

# Reserved buses, UART provisioning, irrigation, lighting and ultrasonic pins.
RESERVED_PINS = {1, 3, 16, 17, 18, 19, 22, 23, 26, 27, 32, 33}


def refill_pin(value):
    pin = cv.int_(str(value).removeprefix("GPIO"))
    if pin in RESERVED_PINS or pin not in {0, 2, 4, 5, 12, 13, 14, 15, 21, 25}:
        raise cv.Invalid("Refill relay pin conflicts with reserved hardware or is not an ESP32 output")
    return pin


def validate_timing(config):
    interval = config["refill_monitor_interval"].total_milliseconds
    timeout = config["reservoir_read_timeout"].total_milliseconds
    window = config["refill_no_flow_timeout"].total_milliseconds
    if not 250 <= interval <= 10000 or not 100 <= timeout < interval:
        raise cv.Invalid("Require 250ms <= refill interval <= 10s and 100ms <= read timeout < interval")
    if not interval <= window <= 600000:
        raise cv.Invalid("Require refill interval <= no-flow timeout <= 10min")
    return config


CONFIG_SCHEMA = cv.All(cv.Schema({
    cv.GenerateID(): cv.declare_id(GrowBudComponent),
    cv.Optional("refill_hardware_enabled", default=False): cv.boolean,
    cv.Optional("refill_relay_pin", default=25): refill_pin,
    cv.Optional("refill_monitor_interval", default="2s"): cv.positive_time_period_milliseconds,
    cv.Optional("reservoir_read_timeout", default="1s"): cv.positive_time_period_milliseconds,
    cv.Optional("refill_no_flow_timeout", default="30s"): cv.positive_time_period_milliseconds,
    cv.Optional("refill_minimum_gain", default=0.25): cv.float_range(min=0, min_included=False),
}).extend(cv.COMPONENT_SCHEMA), validate_timing)


def validate_hardware(config):
    full = fv.full_config.get()
    relay = next((s for s in full.get("switch", [])
                  if str(s.get(CONF_ID, "")).endswith("_refill_hardware_relay")), None)
    if config["refill_hardware_enabled"]:
        if full.get("esp32", {}).get("variant") != "ESP32":
            raise cv.Invalid("The refill GPIO allocation is validated for classic ESP32 modules only")
        if relay is None or relay.get("platform") != "gpio":
            raise cv.Invalid("Enable refill hardware using packages/refill-relay.yaml")
        if relay["pin"]["number"] != config["refill_relay_pin"]:
            raise cv.Invalid("Refill relay pin must match growbud.refill_relay_pin")
    elif relay is not None:
        raise cv.Invalid("A refill relay requires refill_hardware_enabled")
    # Apply reservations to optional safety inputs as well as relay outputs.
    for sensor in full.get("binary_sensor", []):
        if str(sensor.get(CONF_ID, "")).endswith(("_refill_high_water_input", "_refill_supply_low_input")):
            if not config["refill_hardware_enabled"]:
                raise cv.Invalid("Refill safety inputs require the refill relay package")
            if sensor["pin"]["number"] in RESERVED_PINS:
                raise cv.Invalid("Refill safety input conflicts with a reserved GPIO")
    return config


FINAL_VALIDATE_SCHEMA = validate_hardware


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.refill().set_hardware_enabled(config["refill_hardware_enabled"]))
    cg.add(var.refill().set_timing(
        config["refill_monitor_interval"], config["reservoir_read_timeout"],
        config["refill_no_flow_timeout"], config["refill_minimum_gain"]))
