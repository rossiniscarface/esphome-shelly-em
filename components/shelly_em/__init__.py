"""Shelly Pro 3EM emulation for ESPHome (ESP8266 and ESP32).

Serves the Shelly Gen2 HTTP RPC API with the values of ESPHome sensors, so batteries and inverters that use a
Shelly meter for zero feed-in (e.g. the Solakon ONE) can read any meter ESPHome can read. Announces itself via mDNS
(_shelly._tcp) the way a real Shelly does.
"""

import esphome.codegen as cg
from esphome.components import sensor, web_server_base
from esphome.components.web_server_base import CONF_WEB_SERVER_BASE_ID
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_PORT, CONF_POWER
from esphome.core import CORE, Lambda
import esphome.final_validate as fv

CODEOWNERS = ["@rossiniscarface"]
DEPENDENCIES = ["network"]
AUTO_LOAD = ["web_server_base", "mdns"]

CONF_ENERGY_IMPORT = "energy_import"
CONF_ENERGY_EXPORT = "energy_export"
CONF_TIMEOUT = "timeout"
CONF_OFFSET = "offset"
CONF_GEN = "gen"
CONF_FIRMWARE_VERSION = "firmware_version"
CONF_FW_ID = "fw_id"
CONF_MDNS = "mdns"

# What a real Pro 3EM reports. The firmware strings are the ones the emulation was first tested with on a
# Solakon ONE (https://github.com/sdeigm/uni-meter/issues/267).
MODEL = "SPEM-003CEBEU"
APP = "Pro3EM"
DEFAULT_FIRMWARE_VERSION = "1.7.1"
DEFAULT_FW_ID = "20250924-062729/1.7.1-gd336f31"

shelly_em_ns = cg.esphome_ns.namespace("shelly_em")
ShellyEm = shelly_em_ns.class_("ShellyEm", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ShellyEm),
        cv.GenerateID(CONF_WEB_SERVER_BASE_ID): cv.use_id(web_server_base.WebServerBase),
        cv.Required(CONF_POWER): cv.use_id(sensor.Sensor),
        cv.Optional(CONF_ENERGY_IMPORT): cv.use_id(sensor.Sensor),
        cv.Optional(CONF_ENERGY_EXPORT): cv.use_id(sensor.Sensor),
        cv.Optional(CONF_TIMEOUT, default="10s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_OFFSET, default=0): cv.int_range(min=-10000, max=10000),
        cv.Optional(CONF_GEN, default=2): cv.int_range(min=2, max=4),
        cv.Optional(CONF_FIRMWARE_VERSION, default=DEFAULT_FIRMWARE_VERSION): cv.string_strict,
        cv.Optional(CONF_FW_ID, default=DEFAULT_FW_ID): cv.string_strict,
        cv.Optional(CONF_MDNS, default=True): cv.boolean,
    }
).extend(cv.COMPONENT_SCHEMA)


def _final_validate(config):
    full = fv.full_config.get()
    # A battery only asks on port 80
    web = full.get("web_server_base") or {}
    port = (full.get("web_server") or {}).get(CONF_PORT, web.get(CONF_PORT, 80))
    if port != 80:
        raise cv.Invalid(f"shelly_em needs the web server on port 80 (a battery only asks there), not {port}")

    if not config[CONF_MDNS]:
        return
    mdns = full.get("mdns")
    if mdns is None or mdns.get("disabled"):
        raise cv.Invalid("shelly_em announces itself via mDNS: do not disable mdns, or set 'mdns: false'")
    txt = {
        "id": Lambda("return esphome::shelly_em::device_id();"),
        "mac": Lambda("return esphome::shelly_em::mac_pretty();"),
        # A real Pro 3EM announces "Pro3EM" here as far as known (like "app" in Shelly.GetDeviceInfo). The emulation
        # keeps "shellypro3em" because that is what the Solakon ONE was tested with; "Pro3EM" is untested with it.
        "app": "shellypro3em",
        "model": MODEL,
        "gen": str(config[CONF_GEN]),
        "ver": config[CONF_FIRMWARE_VERSION],
        "fw_id": config[CONF_FW_ID],
        "arch": "esp32" if CORE.is_esp32 else "esp8266",
    }
    services = mdns.setdefault("services", [])
    # Added here (not in to_code) so the mdns component counts the service and its dynamic TXT values
    services.append({"service": "_shelly", "protocol": "_tcp", "port": 80, "txt": dict(txt)})
    if CORE.is_esp8266:
        # ESP8266 merges these TXT records into the _http service of the web server, like a real Shelly has them.
        # ESP-IDF cannot announce a second _http service.
        services.append({"service": "_http", "protocol": "_tcp", "port": 80, "txt": dict(txt)})


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    base = await cg.get_variable(config[CONF_WEB_SERVER_BASE_ID])
    cg.add(var.set_web_server_base(base))
    cg.add(var.set_power_sensor(await cg.get_variable(config[CONF_POWER])))
    if CONF_ENERGY_IMPORT in config:
        cg.add(var.set_import_sensor(await cg.get_variable(config[CONF_ENERGY_IMPORT])))
    if CONF_ENERGY_EXPORT in config:
        cg.add(var.set_export_sensor(await cg.get_variable(config[CONF_ENERGY_EXPORT])))
    cg.add(var.set_timeout(config[CONF_TIMEOUT]))
    cg.add(var.set_offset(config[CONF_OFFSET]))
    cg.add(var.set_gen(config[CONF_GEN]))
    cg.add(var.set_firmware(config[CONF_FIRMWARE_VERSION], config[CONF_FW_ID]))
