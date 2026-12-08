#include "pace_paceic.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "esphome/core/log.h"

namespace esphome {
namespace pace_paceic {

static const char *const TAG = "pace_paceic";

static const uint8_t CID1_BATTERY = 0x46;
static const uint8_t CID2_ANALOG = 0x42;
static const uint8_t CID2_STATUS = 0x44;
static const uint8_t CID2_SWITCH = 0x99;
static const uint8_t CID2_CHARGE_MOSFET = 0x9A;
static const uint8_t CID2_DISCHARGE_MOSFET = 0x9B;
static const size_t RX_MAX = 512;

// Switch commands : CID2 and INFO byte for on / off
struct SwitchCommand {
  uint8_t cid2;
  uint8_t on;
  uint8_t off;
};
static const SwitchCommand SWITCH_COMMANDS[SWITCH_COUNT] = {
    {CID2_SWITCH, 0x0C, 0x0D},           // buzzer alarm
    {CID2_SWITCH, 0x07, 0x06},           // LED alarm
    {CID2_SWITCH, 0x0B, 0x0A},           // charge current limiter
    {CID2_SWITCH, 0x09, 0x08},           // limiter low gear (off = high gear)
    {CID2_CHARGE_MOSFET, 0x01, 0x00},    // charge MOSFET
    {CID2_DISCHARGE_MOSFET, 0x01, 0x00}, // discharge MOSFET
};

static int hex_nibble(uint8_t c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  return -1;
}

// Reads 2 ASCII hex chars at pos as a byte, -1 on error
static int hex_byte(const std::vector<uint8_t> &s, size_t pos) {
  if (pos + 1 >= s.size())
    return -1;
  int hi = hex_nibble(s[pos]), lo = hex_nibble(s[pos + 1]);
  if (hi < 0 || lo < 0)
    return -1;
  return (hi << 4) | lo;
}

static void append_hex(std::vector<uint8_t> &out, uint32_t value, uint8_t digits) {
  static const char *const HEX_CHARS = "0123456789ABCDEF";
  for (int i = digits - 1; i >= 0; i--)
    out.push_back(HEX_CHARS[(value >> (i * 4)) & 0x0F]);
}

// LENGTH field : 4 bit checksum + 12 bit LENID (number of INFO ASCII chars)
static uint16_t length_field(uint16_t lenid) {
  uint16_t sum = (lenid & 0x0F) + ((lenid >> 4) & 0x0F) + ((lenid >> 8) & 0x0F);
  uint16_t lchk = (~sum + 1) & 0x0F;
  return (lchk << 12) | (lenid & 0x0FFF);
}

// CHKSUM : two's complement of the sum of all chars between '~' and CHKSUM
static uint16_t frame_checksum(const uint8_t *data, size_t len) {
  uint32_t sum = 0;
  for (size_t i = 0; i < len; i++)
    sum += data[i];
  return (uint16_t) ((~sum + 1) & 0xFFFF);
}

// Payload bytes as hex text for the logs (no dependency on ESPHome string helpers)
static std::string to_hex(const uint8_t *data, size_t len) {
  static const char *const HEX_CHARS = "0123456789ABCDEF";
  std::string out;
  out.reserve(len * 2);
  for (size_t i = 0; i < len; i++) {
    out.push_back(HEX_CHARS[data[i] >> 4]);
    out.push_back(HEX_CHARS[data[i] & 0x0F]);
  }
  return out;
}

static uint16_t be16(const uint8_t *p) { return (uint16_t(p[0]) << 8) | p[1]; }

void PacePaceicComponent::add_sensor(uint8_t address, uint8_t type, sensor::Sensor *sens) {
  if (type >= SENSOR_COUNT)
    return;
  PacePack *pack = this->get_pack_(address);
  pack->sensors[type] = sens;
  if (type >= SENSOR_SETTING_FIRST && type <= SENSOR_SETTING_LAST)
    pack->has_settings = true;
}

void PacePaceicComponent::add_setting_listener(uint8_t address, uint8_t index, SettingListener listener) {
  if (index >= SETTING_COUNT)
    return;
  PacePack *pack = this->get_pack_(address);
  pack->setting_listeners[index].push_back(std::move(listener));
  pack->has_settings = true;
}

void PacePaceicComponent::add_switch_listener(uint8_t address, uint8_t type, SwitchListener listener) {
  if (type >= SWITCH_COUNT)
    return;
  this->get_pack_(address)->switch_listeners[type].push_back(std::move(listener));
}

void PacePaceicComponent::queue_write_(const Request &req) {
  // writes go ahead of the polling queue
  this->queue_.insert(this->queue_.begin(), req);
}

bool PacePaceicComponent::write_setting(uint8_t address, uint8_t index, float value) {
  if (index >= SETTING_COUNT)
    return false;
  PacePack *pack = this->get_pack_(address);
  const SettingField &field = SETTING_FIELDS[index];
  auto it = pack->setting_payloads.find(field.cid2);
  if (it == pack->setting_payloads.end()) {
    ESP_LOGW(TAG, "Pack %u: settings 0x%02X not read yet, write refused (try again in a minute)", address,
             field.cid2);
    return false;
  }
  std::vector<uint8_t> payload = it->second;
  if (field.offset + field.size > payload.size())
    return false;

  float raw;
  switch (field.decode) {
    case DECODE_MILLI:
      raw = value * 1000.0f;
      break;
    case DECODE_DECI:
      raw = value * 10.0f;
      break;
    case DECODE_X25:
      raw = value / 25.0f;
      break;
    case DECODE_NEG:
      raw = std::fabs(value);
      break;
    case DECODE_TEMP:
      raw = value * 10.0f + 2730.0f;
      break;
    default:
      raw = value;
      break;
  }
  long r = lroundf(raw);
  long max = field.size == 2 ? 0xFFFF : 0xFF;
  if (r < 0 || r > max) {
    ESP_LOGW(TAG, "Pack %u: value %.3f out of range for setting %u, write refused", address, value, index);
    return false;
  }
  if (field.size == 2) {
    payload[field.offset] = (r >> 8) & 0xFF;
    payload[field.offset + 1] = r & 0xFF;
  } else {
    payload[field.offset] = r & 0xFF;
  }
  // keep the cache in step so a second write to the same group does not undo this one
  it->second = payload;

  // discharge currents are read back negative but written as positive amps (PbmsTools)
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    const SettingField &f = SETTING_FIELDS[i];
    if (f.cid2 != field.cid2 || f.decode != DECODE_NEG || f.size != 2)
      continue;
    int16_t v = (int16_t) be16(payload.data() + f.offset);
    uint16_t a = (uint16_t) (v < 0 ? -v : v);
    payload[f.offset] = a >> 8;
    payload[f.offset + 1] = a & 0xFF;
  }
  payload.resize(setting_write_length(field.cid2, payload.size()));

  Request req{address, setting_write_cid2(field.cid2), true, payload, field.cid2};
  ESP_LOGI(TAG, "Pack %u: writing setting %u = %.3f (command 0x%02X, payload %s)", address, index, value, req.cid2,
           to_hex(payload.data(), payload.size()).c_str());
  this->queue_write_(req);
  return true;
}

bool PacePaceicComponent::write_switch(uint8_t address, uint8_t type, bool on) {
  if (type >= SWITCH_COUNT)
    return false;
  const SwitchCommand &cmd = SWITCH_COMMANDS[type];
  Request req{address, cmd.cid2, true, {on ? cmd.on : cmd.off}, CID2_STATUS};
  ESP_LOGI(TAG, "Pack %u: switch %u %s (command 0x%02X %02X)", address, type, on ? "ON" : "OFF", cmd.cid2,
           req.info[0]);
  this->queue_write_(req);
  return true;
}

PacePack *PacePaceicComponent::get_pack_(uint8_t address) {
  for (auto *pack : this->packs_) {
    if (pack->address == address)
      return pack;
  }
  auto *pack = new PacePack();
  pack->address = address;
  this->packs_.push_back(pack);
  return pack;
}

void PacePaceicComponent::setup() {
  if (this->flow_control_pin_ != nullptr) {
    this->flow_control_pin_->setup();
    this->flow_control_pin_->digital_write(false);
  }
  this->rx_.reserve(RX_MAX);
}

void PacePaceicComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "PACE paceic (protocol 0x%02X):", this->protocol_version_);
  ESP_LOGCONFIG(TAG, "  Request throttle: %u ms", (unsigned) this->request_throttle_);
  ESP_LOGCONFIG(TAG, "  Response timeout: %u ms", (unsigned) this->response_timeout_);
  LOG_PIN("  Flow control pin: ", this->flow_control_pin_);
  for (auto *pack : this->packs_)
    ESP_LOGCONFIG(TAG, "  Pack address: %u", pack->address);
  LOG_UPDATE_INTERVAL(this);
}

void PacePaceicComponent::update() {
  if (!this->queue_.empty() || this->waiting_) {
    ESP_LOGW(TAG, "Previous poll cycle still running, skipping this one (increase update_interval)");
    return;
  }
  for (auto *pack : this->packs_) {
    this->queue_.push_back({pack->address, CID2_ANALOG});
    this->queue_.push_back({pack->address, CID2_STATUS});
    // Settings change rarely : one settings command per pack and per cycle, round robin
    if (pack->has_settings) {
      this->queue_.push_back({pack->address, SETTING_COMMANDS[pack->next_setting_command]});
      pack->next_setting_command = (pack->next_setting_command + 1) % SETTING_COMMAND_COUNT;
    }
  }
}

void PacePaceicComponent::send_request_(const Request &req) {
  std::vector<uint8_t> frame;
  frame.reserve(20);
  frame.push_back('~');
  append_hex(frame, this->protocol_version_, 2);
  append_hex(frame, req.address, 2);
  append_hex(frame, CID1_BATTERY, 2);
  append_hex(frame, req.cid2, 2);
  if (req.write) {
    append_hex(frame, length_field(req.info.size() * 2), 4);
    for (uint8_t b : req.info)
      append_hex(frame, b, 2);
  } else if (req.cid2 == CID2_ANALOG || req.cid2 == CID2_STATUS) {
    // INFO = pack address
    append_hex(frame, length_field(2), 4);
    append_hex(frame, req.address, 2);
  } else {
    // settings reads carry no INFO
    append_hex(frame, length_field(0), 4);
  }
  append_hex(frame, frame_checksum(frame.data() + 1, frame.size() - 1), 4);
  frame.push_back('\r');
  this->last_request_ = frame;

  ESP_LOGD(TAG, "Pack %u: request 0x%02X %.*s", req.address, req.cid2, (int) frame.size() - 1,
           (const char *) frame.data());

  if (this->flow_control_pin_ != nullptr)
    this->flow_control_pin_->digital_write(true);
  this->write_array(frame.data(), frame.size());
  if (this->flow_control_pin_ != nullptr) {
    this->flush();
    this->flow_control_pin_->digital_write(false);
  }
}

void PacePaceicComponent::finish_request_() {
  this->waiting_ = false;
  this->rx_.clear();
}

void PacePaceicComponent::loop() {
  const uint32_t now = millis();

  // Nothing outstanding : drop stray bytes, then send the next request
  if (!this->waiting_) {
    uint8_t byte;
    while (this->available() > 0)
      this->read_byte(&byte);
    if (!this->queue_.empty() && now - this->last_send_ >= this->request_throttle_) {
      this->current_ = this->queue_.front();
      this->queue_.erase(this->queue_.begin());
      this->rx_.clear();
      this->send_request_(this->current_);
      this->waiting_ = true;
      this->last_send_ = now;
      this->last_activity_ = now;
    }
    return;
  }

  // Waiting for an answer
  while (this->available() > 0) {
    uint8_t byte;
    this->read_byte(&byte);
    this->last_activity_ = now;
    if (this->rx_.empty() && byte != '~')
      continue;
    if (byte == '~')
      this->rx_.clear();
    this->rx_.push_back(byte);
    if (byte == '\r') {
      this->handle_frame_();
      if (!this->waiting_)
        return;
      this->rx_.clear();
      continue;
    }
    if (this->rx_.size() >= RX_MAX) {
      ESP_LOGW(TAG, "Pack %u: response too long, dropped", this->current_.address);
      this->rx_.clear();
    }
  }

  if (now - this->last_activity_ >= this->response_timeout_) {
    PacePack *pack = this->get_pack_(this->current_.address);
    pack->errors++;
    ESP_LOGW(TAG, "Pack %u: no answer to request 0x%02X within %u ms (%u errors)", this->current_.address,
             this->current_.cid2, (unsigned) this->response_timeout_, (unsigned) pack->errors);
    this->finish_request_();
  }
}

// Validates rx_ and dispatches it. Frames that do not answer the current request
// (e.g. another master on the bus) are ignored and the request keeps waiting.
void PacePaceicComponent::handle_frame_() {
  const std::vector<uint8_t> &f = this->rx_;
  const size_t n = f.size();
  // RS485 modules that echo our own transmission
  if (f == this->last_request_)
    return;
  // '~' + VER ADR CID1 RTN (8) + LENGTH (4) + CHKSUM (4) + '\r'
  if (n < 18) {
    ESP_LOGV(TAG, "Short frame ignored (%u bytes)", (unsigned) n);
    return;
  }
  int ver = hex_byte(f, 1), adr = hex_byte(f, 3), cid1 = hex_byte(f, 5), rtn = hex_byte(f, 7);
  int l_hi = hex_byte(f, 9), l_lo = hex_byte(f, 11);
  int c_hi = hex_byte(f, n - 5), c_lo = hex_byte(f, n - 3);
  if (ver < 0 || adr < 0 || cid1 < 0 || rtn < 0 || l_hi < 0 || l_lo < 0 || c_hi < 0 || c_lo < 0) {
    ESP_LOGV(TAG, "Malformed frame ignored");
    return;
  }
  uint16_t checksum = (c_hi << 8) | c_lo;
  if (checksum != frame_checksum(f.data() + 1, n - 6)) {
    ESP_LOGW(TAG, "Pack %u: checksum error, frame ignored: %.*s", this->current_.address, (int) n - 1,
             (const char *) f.data());
    return;
  }
  if (rtn >= 0x40) {
    ESP_LOGW(TAG, "Request from another master seen on the bus (address %d, command 0x%02X). "
                  "Make sure no pack is set to the master DIP address.",
             adr, rtn);
    return;
  }
  if (adr != this->current_.address) {
    ESP_LOGW(TAG, "Answer from address %d while waiting for pack %u, ignored", adr, this->current_.address);
    return;
  }
  PacePack *pack = this->get_pack_(this->current_.address);
  if (this->current_.write) {
    if (rtn != 0) {
      pack->errors++;
      ESP_LOGW(TAG, "Pack %u: write 0x%02X refused, RTN 0x%02X", pack->address, this->current_.cid2, rtn);
    } else {
      ESP_LOGI(TAG, "Pack %u: write 0x%02X accepted", pack->address, this->current_.cid2);
    }
    // read back so the entities show what the pack really holds
    if (this->current_.reread_cid2 != 0)
      this->queue_write_({pack->address, this->current_.reread_cid2});
    this->finish_request_();
    return;
  }
  if (rtn != 0) {
    pack->errors++;
    ESP_LOGW(TAG, "Pack %u: request 0x%02X refused, RTN 0x%02X", pack->address, this->current_.cid2, rtn);
    this->finish_request_();
    return;
  }
  uint16_t lenid = ((l_hi << 8) | l_lo) & 0x0FFF;
  if ((size_t) (13 + lenid + 5) != n || (lenid % 2) != 0) {
    ESP_LOGW(TAG, "Pack %u: length field %u does not match frame size %u", pack->address, lenid, (unsigned) n);
    this->finish_request_();
    return;
  }
  std::vector<uint8_t> info(lenid / 2);
  for (size_t i = 0; i < info.size(); i++) {
    int b = hex_byte(f, 13 + i * 2);
    if (b < 0) {
      ESP_LOGW(TAG, "Pack %u: invalid hex in payload", pack->address);
      this->finish_request_();
      return;
    }
    info[i] = b;
  }
  ESP_LOGV(TAG, "Pack %u: answer to 0x%02X, %u payload bytes", pack->address, this->current_.cid2,
           (unsigned) info.size());
  if (this->current_.cid2 == CID2_ANALOG)
    this->handle_analog_(pack, info.data(), info.size());
  else if (this->current_.cid2 == CID2_STATUS)
    this->handle_status_(pack, info.data(), info.size());
  else
    this->handle_setting_(pack, this->current_.cid2, info.data(), info.size());
  this->finish_request_();
}

void PacePaceicComponent::publish_(PacePack *pack, uint8_t type, float value) {
  sensor::Sensor *s = pack->sensors[type];
  if (s != nullptr)
    s->publish_state(value);
  if (type >= SENSOR_SETTING_FIRST && type <= SENSOR_SETTING_LAST) {
    for (auto &listener : pack->setting_listeners[type - SENSOR_SETTING_FIRST])
      listener(value);
  }
}

void PacePaceicComponent::publish_switch_(PacePack *pack, uint8_t type, bool on) {
  for (auto &listener : pack->switch_listeners[type])
    listener(on);
}

// Analog information (0x42) payload :
//   flag, address, cell count, cell mV x n (u16), temp count, temp 0.1K x m (u16),
//   current 10mA (s16), voltage mV (u16), remaining 10mAh (u16), user defined (u8),
//   full 10mAh (u16), cycles (u16), design 10mAh (u16)
void PacePaceicComponent::handle_analog_(PacePack *pack, const uint8_t *p, size_t len) {
  size_t pos = 2;
  if (len < 3) {
    ESP_LOGW(TAG, "Pack %u: analog payload too short", pack->address);
    return;
  }
  uint8_t cells = p[pos++];
  if (pos + cells * 2 + 1 > len) {
    ESP_LOGW(TAG, "Pack %u: analog payload too short for %u cells", pack->address, cells);
    return;
  }
  float min_v = NAN, max_v = NAN, sum_v = 0;
  uint8_t min_cell = 0, max_cell = 0;
  for (uint8_t i = 0; i < cells; i++, pos += 2) {
    float v = be16(p + pos) * 0.001f;
    if (i < MAX_CELLS)
      this->publish_(pack, SENSOR_CELL_VOLTAGE_FIRST + i, v);
    sum_v += v;
    if (std::isnan(min_v) || v < min_v) {
      min_v = v;
      min_cell = i + 1;
    }
    if (std::isnan(max_v) || v > max_v) {
      max_v = v;
      max_cell = i + 1;
    }
  }
  uint8_t temps = p[pos++];
  // temps + current, voltage, remaining (2 bytes each) + user defined (1)
  if (pos + temps * 2 + 7 > len) {
    ESP_LOGW(TAG, "Pack %u: analog payload too short for %u temperatures", pack->address, temps);
    return;
  }
  for (uint8_t i = 0; i < temps; i++, pos += 2) {
    float t = ((int) be16(p + pos) - 2731) * 0.1f;
    if (i < MAX_TEMPS)
      this->publish_(pack, SENSOR_TEMPERATURE_FIRST + i, t);
  }
  float current = (int16_t) be16(p + pos) * 0.01f;
  pos += 2;
  float voltage = be16(p + pos) * 0.001f;
  pos += 2;
  float remaining = be16(p + pos) * 0.01f;
  pos += 2;
  uint8_t user_defined = p[pos++];
  float full = NAN, design = NAN, cycles = NAN;
  if (pos + 2 <= len) {
    full = be16(p + pos) * 0.01f;
    pos += 2;
  }
  if (pos + 2 <= len) {
    cycles = be16(p + pos);
    pos += 2;
  }
  if (pos + 2 <= len) {
    design = be16(p + pos) * 0.01f;
    pos += 2;
  }
  // User defined byte : 2 or 3 on most firmwares, 9 on P16S100A-41301 ; the layout is the same
  ESP_LOGV(TAG, "Pack %u: user defined byte %u", pack->address, user_defined);

  this->publish_(pack, SENSOR_CELL_COUNT, cells);
  if (cells > 0) {
    this->publish_(pack, SENSOR_MIN_CELL_VOLTAGE, min_v);
    this->publish_(pack, SENSOR_MAX_CELL_VOLTAGE, max_v);
    this->publish_(pack, SENSOR_MIN_VOLTAGE_CELL, min_cell);
    this->publish_(pack, SENSOR_MAX_VOLTAGE_CELL, max_cell);
    this->publish_(pack, SENSOR_AVERAGE_CELL_VOLTAGE, sum_v / cells);
    this->publish_(pack, SENSOR_DELTA_CELL_VOLTAGE, max_v - min_v);
  }
  this->publish_(pack, SENSOR_CURRENT, current);
  this->publish_(pack, SENSOR_POWER, current * voltage);
  this->publish_(pack, SENSOR_REMAINING_CAPACITY, remaining);
  this->publish_(pack, SENSOR_FULL_CAPACITY, full);
  this->publish_(pack, SENSOR_DESIGN_CAPACITY, design);
  this->publish_(pack, SENSOR_CYCLE_COUNT, cycles);
  if (full > 0)
    this->publish_(pack, SENSOR_STATE_OF_CHARGE, std::min(100.0f, roundf(remaining / full * 100.0f)));
  if (design > 0 && full > 0)
    this->publish_(pack, SENSOR_STATE_OF_HEALTH, std::min(100.0f, roundf(full / design * 100.0f)));
  // published last : YamBMS uses it as the "fresh data" signal
  this->publish_(pack, SENSOR_TOTAL_VOLTAGE, voltage);
}

// Status information (0x44) payload :
//   flag, address, cell count, cell warning x n, temp count, temp warning x m,
//   charge current warning, total voltage warning, discharge current warning,
//   protection 1, protection 2, system, configuration, fault, balancing (u16),
//   warning 1, warning 2
void PacePaceicComponent::handle_status_(PacePack *pack, const uint8_t *p, size_t len) {
  size_t pos = 2;
  if (len < 3) {
    ESP_LOGW(TAG, "Pack %u: status payload too short", pack->address);
    return;
  }
  uint8_t cells = p[pos++];
  pos += cells;
  if (pos >= len) {
    ESP_LOGW(TAG, "Pack %u: status payload too short", pack->address);
    return;
  }
  uint8_t temps = p[pos++];
  pos += temps;
  pos += 3;  // charge current, total voltage, discharge current warnings
  if (pos + 9 > len) {
    ESP_LOGW(TAG, "Pack %u: status payload too short (%u bytes)", pack->address, (unsigned) len);
    return;
  }
  this->publish_(pack, SENSOR_PROTECTION_STATUS_1, p[pos]);
  this->publish_(pack, SENSOR_PROTECTION_STATUS_2, p[pos + 1]);
  this->publish_(pack, SENSOR_SYSTEM_STATUS, p[pos + 2]);
  this->publish_(pack, SENSOR_CONFIGURATION_STATUS, p[pos + 3]);
  this->publish_(pack, SENSOR_FAULT_STATUS, p[pos + 4]);
  this->publish_(pack, SENSOR_BALANCING_STATUS, be16(p + pos + 5));
  this->publish_(pack, SENSOR_WARNING_STATUS_1, p[pos + 7]);
  this->publish_(pack, SENSOR_WARNING_STATUS_2, p[pos + 8]);
  const uint8_t system = p[pos + 2], configuration = p[pos + 3];
  this->publish_switch_(pack, SWITCH_BUZZER, configuration & 0x01);
  this->publish_switch_(pack, SWITCH_LED_ALARM, configuration & 0x20);
  this->publish_switch_(pack, SWITCH_CHARGE_CURRENT_LIMITER, configuration & 0x10);
  this->publish_switch_(pack, SWITCH_LOW_GEAR, configuration & 0x08);
  this->publish_switch_(pack, SWITCH_CHARGE_MOSFET, system & 0x02);
  this->publish_switch_(pack, SWITCH_DISCHARGE_MOSFET, system & 0x04);
}

// Settings payloads, layout in pace_paceic_settings.h
void PacePaceicComponent::handle_setting_(PacePack *pack, uint8_t cid2, const uint8_t *p, size_t len) {
  ESP_LOGD(TAG, "Pack %u: settings 0x%02X payload %s", pack->address, cid2, to_hex(p, len).c_str());
  pack->setting_payloads[cid2] = std::vector<uint8_t>(p, p + len);
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    const SettingField &field = SETTING_FIELDS[i];
    if (field.cid2 != cid2)
      continue;
    if (field.offset + field.size > len) {
      ESP_LOGW(TAG, "Pack %u: settings 0x%02X payload too short (%u bytes)", pack->address, cid2, (unsigned) len);
      return;
    }
    const uint8_t *v = p + field.offset;
    uint16_t raw = field.size == 2 ? be16(v) : v[0];
    float value;
    switch (field.decode) {
      case DECODE_MILLI:
        value = raw * 0.001f;
        break;
      case DECODE_DECI:
        value = raw * 0.1f;
        break;
      case DECODE_X25:
        value = raw * 25.0f;
        break;
      case DECODE_NEG:
        value = std::fabs((float) (int16_t) raw);
        break;
      case DECODE_TEMP:
        value = ((int) raw - 2730) * 0.1f;
        break;
      default:
        value = raw;
        break;
    }
    this->publish_(pack, SENSOR_SETTING_FIRST + i, value);
  }
}

}  // namespace pace_paceic
}  // namespace esphome
