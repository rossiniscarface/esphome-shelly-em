# esphome-shelly-em

A small [ESPHome](https://esphome.io) external component that makes an ESP8266 or ESP32 look like a
**Shelly Pro 3EM** energy meter on the LAN. Batteries and inverters that use a Shelly meter for zero feed-in
can then read any meter ESPHome can read: a smart meter reading head, an SML/D0 reader, a Modbus meter or a
Home Assistant sensor.

Tested with a **Solakon ONE** battery and a Siemens AMIS smart meter read by
[esphome-amis](https://github.com/openmeter-at/esphome-amis).

**Status:** 0.1.2. Tested on an ESP32-C6 with a Solakon ONE and on an ESP8266 AMIS reading head at the bench.

## What it does

* Serves the Shelly Gen2 HTTP RPC API on the web server's port 80, without authentication (also when
  `web_server` uses auth):

  | Request | Answer |
  |---|---|
  | `GET /shelly` | device info |
  | `GET /rpc` | list of methods |
  | `GET /rpc/<Method>[?id=0]` | plain result object (what the Solakon ONE polls: `EM.GetStatus`) |
  | `POST /rpc/<Method>` | plain result object |
  | `POST /rpc` with `{"id":1,"method":"EM.GetStatus"}` | JSON-RPC envelope `{"id":1,"src":...,"result":{...}}`; needs `Content-Type: application/json`, else HTTP 400 |

  Methods: `EM.GetStatus`, `EMData.GetStatus`, `EM.GetConfig`, `Shelly.GetDeviceInfo`, `Shelly.ListMethods`.
* Announces the device via mDNS as `_shelly._tcp` with the TXT records of a Pro 3EM (`id`, `mac`, `app`,
  `model`, `gen`, `ver`, `fw_id`, `arch`). On ESP8266 the same TXT records are added to the `_http` service.
* Reports the whole power balance on phase A. Voltage (230 V), frequency (50 Hz) and power factor (1) are nominal
  values, the current is derived from them.
* **Never serves a stale value:** if the power sensor has not published a value within `timeout`,
  `EM.GetStatus` and `EMData.GetStatus` answer HTTP 503. The battery then keeps its last setting or falls back
  instead of regulating on an old reading (for example while a reading head does a slow optical readout).

What it does not do: switches, Modbus TCP, WebSocket or UDP RPC, BLE, three separate phases. For those, see
[Qonstrukt/esphome-shelly-emu](https://github.com/Qonstrukt/esphome-shelly-emu) (ESP32 only).

## Installation

```yaml
external_components:
  - source: github://rossiniscarface/esphome-shelly-em@v0.1.2
    components: [shelly_em]

web_server:
  port: 80          # a battery only asks on port 80

shelly_em:
  power: power_balance          # W, positive = import from the grid, negative = export
  energy_import: energy_import  # Wh (optional)
  energy_export: energy_export  # Wh (optional)
```

Check it from a PC:

```bash
curl http://<device>/rpc/EM.GetStatus
avahi-browse -rt _shelly._tcp
```

Then let the battery search for a Shelly meter (Solakon ONE: in the Solakon app).

## Configuration

| Option | Default | Meaning |
|---|---|---|
| `power` | required | sensor with the power balance in W, + import / − export |
| `energy_import` | none | sensor with the imported energy in Wh (`EMData.GetStatus`); not kWh, so no `multiply: 0.001` on the source sensor |
| `energy_export` | none | sensor with the exported energy in Wh, like `energy_import` |
| `timeout` | `10s` | answer 503 if the power sensor is older than this |
| `offset` | `0` | W added to the reported power (positive: the battery keeps a little import) |
| `gen` | `2` | Shelly generation in `Shelly.GetDeviceInfo` and the mDNS TXT record |
| `firmware_version` | `1.7.1` | reported `ver` |
| `fw_id` | `20250924-062729/1.7.1-gd336f31` | reported `fw_id` |
| `mdns` | `true` | announce `_shelly._tcp`; needs the `mdns` component enabled |

The device id is `shellypro3em-<mac in lowercase hex>`. The mDNS host and instance name stay the ESPHome device
name; if a battery insists on a Shelly name, name the device `shellypro3em-<mac>`.

Only one device on the LAN should emulate a Shelly meter for the same battery.

## Example

[examples/amis-esp12e.yaml](examples/amis-esp12e.yaml): ESP8266 AMIS reading head with esphome-amis.

## License

MIT, see [LICENSE](LICENSE).
