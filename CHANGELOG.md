# Changelog

## 0.1.3 (2026-12-13)

- A power or energy value of ±infinity is ignored like NaN (rounding it was undefined behaviour).
- README: the energy sensors must be in Wh, not kWh. Comments on the mDNS `app` value, the body handling of
  the two web servers and the values shared between the main loop and the ESP32 web server task.
- CI: actions pinned to commit SHAs.

## 0.1.2 (2026-12-13)

- `POST /rpc` without a usable JSON body (none, more than 512 bytes, or sent as form data, which is what `curl -d`
  does) now answers HTTP 400 with an error message instead of the list of methods.
- The body is only taken if it arrived completely for this request. Before, a cut-off body could be picked up
  by the next request at the same address.

## 0.1.1 (2026-12-13)

- ESP32: answer HTTP 503 when the meter data is stale. The ESP-IDF web server sent 500 for every status code it
  does not know (the body already said 503).

## 0.1.0 (2026-12-13)

First version, as an ESPHome external component (it started as a header included from the device YAML).

- Shelly Pro 3EM HTTP RPC API: `EM.GetStatus`, `EMData.GetStatus`, `EM.GetConfig`, `Shelly.GetDeviceInfo`,
  `Shelly.ListMethods`, as `GET`/`POST /rpc/<Method>`, `POST /rpc` (JSON-RPC envelope) and `GET /shelly`.
- mDNS `_shelly._tcp` announced by the component (and the TXT records on `_http` on ESP8266).
- Options `power`, `energy_import`, `energy_export`, `timeout`, `offset`, `gen`, `firmware_version`, `fw_id`,
  `mdns`.
- ESP8266 (Arduino) and ESP32 (ESP-IDF).
