// SPDX-License-Identifier: MIT
// Copyright (c) 2026 rossiniscarface

#include "shelly_em.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace shelly_em {

static const char *const TAG = "shelly_em";

static const char *const MODEL = "SPEM-003CEBEU";
static const char *const APP = "Pro3EM";
static constexpr int32_t NOMINAL_VOLTAGE = 230;
static constexpr int32_t NOMINAL_FREQUENCY = 50;
static constexpr size_t MAX_BODY = 512;

const char *device_id() {
  static char buf[32];
  uint8_t mac[6];
  get_mac_address_raw(mac);
  snprintf(buf, sizeof(buf), "shellypro3em-%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return buf;
}

const char *mac_plain() {
  static char buf[13];
  uint8_t mac[6];
  get_mac_address_raw(mac);
  snprintf(buf, sizeof(buf), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return buf;
}

const char *mac_pretty() {
  static char buf[18];
  uint8_t mac[6];
  get_mac_address_raw(mac);
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return buf;
}

// Path of the request without the query, false if it does not fit
static bool get_path(AsyncWebServerRequest *request, char *out, size_t size) {
#ifdef USE_ESP32
  char buf[AsyncWebServerRequest::URL_BUF_SIZE];
  auto url = request->url_to(buf);
  size_t len = url.size();
  const char *str = url.c_str();
#else
  const String &url = request->url();
  size_t len = url.length();
  const char *str = url.c_str();
#endif
  if (len >= size) {
    out[0] = '\0';
    return false;
  }
  memcpy(out, str, len);
  out[len] = '\0';
  return true;
}

// Appends a number given in hundredths with two decimals ("-12.34"); no float printf needed
static void add_fixed2(std::string &out, int64_t centi) {
  char buf[24];
  uint64_t mag = centi < 0 ? (uint64_t) (-centi) : (uint64_t) centi;
  snprintf(buf, sizeof(buf), "%s%llu.%02u", centi < 0 ? "-" : "", (unsigned long long) (mag / 100),
           (unsigned) (mag % 100));
  out += buf;
}

static void add_field(std::string &out, const char *key, int64_t centi) {
  out += '"';
  out += key;
  out += "\":";
  add_fixed2(out, centi);
  out += ',';
}

static int64_t energy_centi(sensor::Sensor *sensor) {
  if (sensor == nullptr || !sensor->has_state() || !std::isfinite(sensor->state))
    return 0;
  return llround((double) sensor->state * 100.0);
}

// Error object in the format a real Shelly uses: {"code":404,"message":"No handler for X"}
static int error(std::string &out, int code, const char *message) {
  char buf[96];
  snprintf(buf, sizeof(buf), "{\"code\":%d,\"message\":\"%s\"}", code, message);
  out = buf;
  return code;
}

// Minimal JSON scan: value of a key in the outermost object (string without quotes, or the raw token)
static bool top_level_value(const std::string &json, const char *key, std::string &value) {
  int depth = 0;
  size_t key_len = strlen(key);
  for (size_t i = 0; i < json.size(); i++) {
    char c = json[i];
    if (c == '{' || c == '[') {
      depth++;
    } else if (c == '}' || c == ']') {
      depth--;
    } else if (c == '"') {
      size_t end = json.find('"', i + 1);
      if (end == std::string::npos)
        return false;
      bool is_key = depth == 1 && end - i - 1 == key_len && json.compare(i + 1, key_len, key) == 0;
      i = end;
      if (!is_key)
        continue;
      size_t p = json.find_first_not_of(" \t\r\n", i + 1);
      if (p == std::string::npos || json[p] != ':')
        continue;
      p = json.find_first_not_of(" \t\r\n", p + 1);
      if (p == std::string::npos)
        return false;
      if (json[p] == '"') {
        size_t q = json.find('"', p + 1);
        if (q == std::string::npos)
          return false;
        value = json.substr(p + 1, q - p - 1);
      } else {
        size_t q = json.find_first_of(",}] \t\r\n", p);
        value = json.substr(p, q == std::string::npos ? std::string::npos : q - p);
      }
      return true;
    }
  }
  return false;
}

void ShellyEm::setup() {
  this->power_->add_on_state_callback([this](float value) {
    if (!std::isfinite(value))  // lroundf() of NaN or infinity is undefined
      return;
    this->power_w_ = value;
    this->power_ms_ = millis();
    this->has_power_ = true;
  });
  // Without auth: the battery cannot log in, and a real Shelly has auth disabled by default
  this->base_->add_handler_without_auth(this);
}

void ShellyEm::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Shelly Pro 3EM emulation:\n"
                "  Device id: %s\n"
                "  Gen: %u, firmware %s\n"
                "  Timeout: %u ms\n"
                "  Offset: %d W",
                device_id(), (unsigned) this->gen_, this->fw_ver_, (unsigned) this->timeout_ms_,
                (int) this->offset_w_);
}

bool ShellyEm::canHandle(AsyncWebServerRequest *request) const {
  if (request->method() != HTTP_GET && request->method() != HTTP_POST)
    return false;
  char path[64];
  if (!get_path(request, path, sizeof(path)))
    return false;
  return strcmp(path, "/shelly") == 0 || strcmp(path, "/rpc") == 0 || strncmp(path, "/rpc/", 5) == 0;
}

void ShellyEm::handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
  if (index == 0) {
    this->body_.clear();
    this->body_request_ = request;
    this->body_total_ = total;
  }
  if (this->body_request_ != request || total > MAX_BODY)
    return;
  this->body_.append(reinterpret_cast<const char *>(data), len);
}

void ShellyEm::handleRequest(AsyncWebServerRequest *request) {
  char path[64];
  get_path(request, path, sizeof(path));
  std::string body;
  bool too_long = false;
  if (this->body_request_ == request) {
    // Only a complete body counts: a request whose body was cut off never gets here, and the next request can
    // have the same address (the ESP-IDF server keeps the request object on the stack).
    too_long = this->body_total_ > MAX_BODY;
    if (!too_long && this->body_.size() == this->body_total_)
      body.swap(this->body_);
    this->body_.clear();
    this->body_request_ = nullptr;
  }

  std::string out;
  out.reserve(720);
  int code;
  if (strcmp(path, "/shelly") == 0) {
    code = this->build_result("Shelly.GetDeviceInfo", out);
  } else if (strncmp(path, "/rpc/", 5) == 0 && path[5] != '\0') {
    code = this->build_result(path + 5, out);
  } else if (request->method() == HTTP_POST) {
    // Form data (curl -d) never arrives as a body. Without any Content-Type the ESP8266 server passes the body on,
    // the ESP-IDF one does not (then 400 here).
    if (too_long) {
      code = error(out, 400, "Request too long");
    } else if (body.empty()) {
      code = error(out, 400, "No JSON body (Content-Type: application/json)");
    } else {
      code = this->rpc_envelope(body, out);
    }
  } else {
    code = this->build_result("Shelly.ListMethods", out);
  }
  ESP_LOGV(TAG, "%s -> %d", path, code);
#ifdef USE_ESP32
  if (code == 503) {
    // The ESP-IDF web server only knows a few status codes and sends 500 for the others: set the line ourselves
    auto *response = request->beginResponse(code, "application/json", out);
    httpd_resp_set_status(*request, "503 Service Unavailable");
    request->send(response);
    return;
  }
#endif
  request->send(code, "application/json", out.c_str());
}

bool ShellyEm::power_valid_() const {
  return this->has_power_ && (millis() - this->power_ms_) <= this->timeout_ms_;
}

int ShellyEm::build_result(const char *method, std::string &out) const {
  if (strcmp(method, "EM.GetStatus") == 0) {
    if (!this->power_valid_())
      return error(out, 503, "No valid meter data available");
    int32_t p = (int32_t) lroundf(this->power_w_) + this->offset_w_;
    int64_t p_c = (int64_t) p * 100;
    int64_t s_c = p_c < 0 ? -p_c : p_c;
    int64_t i_c = (int64_t) llround((double) (p < 0 ? -p : p) / NOMINAL_VOLTAGE * 100.0);
    const int64_t u_c = NOMINAL_VOLTAGE * 100, f_c = NOMINAL_FREQUENCY * 100, pf_c = 100;
    out = "{\"id\":0,";
    add_field(out, "a_current", i_c);
    add_field(out, "a_voltage", u_c);
    add_field(out, "a_act_power", p_c);
    add_field(out, "a_aprt_power", s_c);
    add_field(out, "a_pf", pf_c);
    add_field(out, "a_freq", f_c);
    for (const char *ph : {"b", "c"}) {
      char key[16];
      snprintf(key, sizeof(key), "%s_current", ph);
      add_field(out, key, 0);
      snprintf(key, sizeof(key), "%s_voltage", ph);
      add_field(out, key, u_c);
      snprintf(key, sizeof(key), "%s_act_power", ph);
      add_field(out, key, 0);
      snprintf(key, sizeof(key), "%s_aprt_power", ph);
      add_field(out, key, 0);
      snprintf(key, sizeof(key), "%s_pf", ph);
      add_field(out, key, pf_c);
      snprintf(key, sizeof(key), "%s_freq", ph);
      add_field(out, key, f_c);
    }
    out += "\"n_current\":null,";
    add_field(out, "total_current", i_c);
    add_field(out, "total_act_power", p_c);
    add_field(out, "total_aprt_power", s_c);
    out += "\"user_calibrated_phase\":[]}";
    return 200;
  }
  if (strcmp(method, "EMData.GetStatus") == 0) {
    if (!this->power_valid_())
      return error(out, 503, "No valid meter data available");
    int64_t imp = energy_centi(this->import_), exp = energy_centi(this->export_);
    out = "{\"id\":0,";
    add_field(out, "a_total_act_energy", imp);
    add_field(out, "a_total_act_ret_energy", exp);
    add_field(out, "b_total_act_energy", 0);
    add_field(out, "b_total_act_ret_energy", 0);
    add_field(out, "c_total_act_energy", 0);
    add_field(out, "c_total_act_ret_energy", 0);
    add_field(out, "total_act", imp);
    out += "\"total_act_ret\":";
    add_fixed2(out, exp);
    out += '}';
    return 200;
  }
  if (strcmp(method, "EM.GetConfig") == 0) {
    out = "{\"id\":0,\"name\":null,\"blink_mode_selector\":\"active_energy\",\"phase_selector\":\"a\","
          "\"monitor_phase_sequence\":false,\"ct_type\":\"120A\"}";
    return 200;
  }
  if (strcmp(method, "Shelly.GetDeviceInfo") == 0) {
    char gen[4];
    snprintf(gen, sizeof(gen), "%u", (unsigned) this->gen_);
    out = "{\"name\":null,\"id\":\"";
    out += device_id();
    out += "\",\"mac\":\"";
    out += mac_plain();
    out += "\",\"slot\":1,\"model\":\"";
    out += MODEL;
    out += "\",\"gen\":";
    out += gen;
    out += ",\"fw_id\":\"";
    out += this->fw_id_;
    out += "\",\"ver\":\"";
    out += this->fw_ver_;
    out += "\",\"app\":\"";
    out += APP;
    out += "\",\"auth_en\":false,\"auth_domain\":null,\"profile\":\"triphase\"}";
    return 200;
  }
  if (strcmp(method, "Shelly.ListMethods") == 0) {
    out = "{\"methods\":[\"EM.GetConfig\",\"EM.GetStatus\",\"EMData.GetStatus\",\"Shelly.GetDeviceInfo\","
          "\"Shelly.ListMethods\"]}";
    return 200;
  }
  // Only safe characters of the (client supplied) method name go into the JSON message
  char name[41];
  size_t n = 0;
  for (const char *c = method; *c != '\0' && n < sizeof(name) - 1; c++) {
    if (isalnum((unsigned char) *c) || *c == '.' || *c == '_')
      name[n++] = *c;
  }
  name[n] = '\0';
  char msg[64];
  snprintf(msg, sizeof(msg), "No handler for %s", name);
  return error(out, 404, msg);
}

int ShellyEm::rpc_envelope(const std::string &body, std::string &out) const {
  std::string method, src, id;
  if (!top_level_value(body, "method", method) || method.size() > 40)
    return error(out, 400, "Invalid request");
  for (char c : method) {
    if (!isalnum((unsigned char) c) && c != '.' && c != '_') {
      return error(out, 400, "Invalid request");
    }
  }
  if (!top_level_value(body, "id", id) || id.empty() || id.size() > 10 ||
      id.find_first_not_of("-0123456789") != std::string::npos)
    id = "1";
  top_level_value(body, "src", src);
  for (char c : src) {
    if (!isalnum((unsigned char) c) && c != '-' && c != '_' && c != '.' && c != ':') {
      src.clear();
      break;
    }
  }
  std::string result;
  int code = this->build_result(method.c_str(), result);
  if (code != 200) {
    out = result;
    return code;
  }
  out = "{\"id\":" + id + ",\"src\":\"" + device_id() + "\"";
  if (!src.empty() && src.size() <= 40)
    out += ",\"dst\":\"" + src + "\"";
  out += ",\"result\":" + result + "}";
  return 200;
}

}  // namespace shelly_em
}  // namespace esphome
