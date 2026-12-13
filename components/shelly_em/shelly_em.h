// SPDX-License-Identifier: MIT
// Copyright (c) 2026 rossiniscarface
//
// Shelly Pro 3EM emulation for ESPHome (ESP8266 and ESP32): answers the Shelly Gen2 HTTP RPC API with the values
// of ESPHome sensors, so batteries and inverters that use a Shelly meter for zero feed-in can read any meter.
//
//   GET  /shelly                       device info
//   GET  /rpc                          list of methods
//   GET  /rpc/<Method>[?id=0]          plain result object (what the Solakon ONE polls: EM.GetStatus)
//   POST /rpc/<Method>                 plain result object
//   POST /rpc  {"id":1,"method":...}   JSON-RPC envelope {"id":1,"src":...,"result":{...}}
//
// Methods: EM.GetStatus, EMData.GetStatus, EM.GetConfig, Shelly.GetDeviceInfo, Shelly.ListMethods.
// The whole balance is reported on phase A; voltage and frequency are nominal values. If the power sensor has no
// value younger than the timeout, the status methods answer HTTP 503 instead of a stale value.
// Protocol reference: https://shelly-api-docs.shelly.cloud/gen2/ComponentsAndServices/EM

#pragma once

#include <cstdint>
#include <string>

#include "esphome/core/component.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/web_server_base/web_server_base.h"

namespace esphome {
namespace shelly_em {

// "shellypro3em-<mac in lowercase hex>", the device id of a real Pro 3EM (mDNS TXT "id", RPC "src")
const char *device_id();
// "AABBCCDDEEFF" (Shelly.GetDeviceInfo "mac")
const char *mac_plain();
// "AA:BB:CC:DD:EE:FF" (mDNS TXT "mac")
const char *mac_pretty();

class ShellyEm : public Component, public AsyncWebHandler {
 public:
  void set_web_server_base(web_server_base::WebServerBase *base) { this->base_ = base; }
  void set_power_sensor(sensor::Sensor *s) { this->power_ = s; }
  void set_import_sensor(sensor::Sensor *s) { this->import_ = s; }
  void set_export_sensor(sensor::Sensor *s) { this->export_ = s; }
  void set_timeout(uint32_t ms) { this->timeout_ms_ = ms; }
  void set_offset(int32_t w) { this->offset_w_ = w; }
  void set_gen(uint8_t gen) { this->gen_ = gen; }
  void set_firmware(const char *ver, const char *fw_id) {
    this->fw_ver_ = ver;
    this->fw_id_ = fw_id;
  }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::WIFI - 1.0f; }

  bool canHandle(AsyncWebServerRequest *request) const override;
  bool isRequestHandlerTrivial() const override { return false; }  // POST /rpc carries a JSON body
  void handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) override;
  void handleRequest(AsyncWebServerRequest *request) override;

  // Builds the plain result object of `method` into `out`; returns the HTTP status. Public for tests.
  int build_result(const char *method, std::string &out) const;
  // Answers a JSON-RPC envelope ({"id":1,"src":"x","method":"EM.GetStatus"}). Public for tests.
  int rpc_envelope(const std::string &body, std::string &out) const;

 protected:
  bool power_valid_() const;

  web_server_base::WebServerBase *base_{nullptr};
  sensor::Sensor *power_{nullptr};
  sensor::Sensor *import_{nullptr};
  sensor::Sensor *export_{nullptr};
  uint32_t timeout_ms_{10000};
  int32_t offset_w_{0};
  uint8_t gen_{2};
  const char *fw_ver_{""};
  const char *fw_id_{""};
  // Written in the main loop (sensor callback), read in the web server: on the ESP32 that is the httpd task. No lock
  // on purpose: each value is one aligned 32-bit word or a bool, and a request that sees the new power with the old
  // time (or the other way round) only answers once with a value or a timeout that is off by one update.
  float power_w_{0};
  uint32_t power_ms_{0};
  bool has_power_{false};
  std::string body_;
  const AsyncWebServerRequest *body_request_{nullptr};
  size_t body_total_{0};
};

}  // namespace shelly_em
}  // namespace esphome
