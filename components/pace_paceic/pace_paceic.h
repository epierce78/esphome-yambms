#pragma once

// PACE BMS "paceic" protocol version 0x25.
// Frame : '~' VER ADR CID1 CID2/RTN LENGTH INFO CHKSUM '\r', every field ASCII hex.
// The ESP is the only master on the bus and polls each registered pack address.

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/components/uart/uart.h"
#include "esphome/components/sensor/sensor.h"
#include "pace_paceic_settings.h"

namespace esphome {
namespace pace_paceic {

static const uint8_t MAX_CELLS = 16;
static const uint8_t MAX_TEMPS = 6;

enum PaceSensorType : uint8_t {
  // analog information
  SENSOR_TOTAL_VOLTAGE = 0,
  SENSOR_CURRENT,
  SENSOR_POWER,
  SENSOR_REMAINING_CAPACITY,
  SENSOR_FULL_CAPACITY,
  SENSOR_DESIGN_CAPACITY,
  SENSOR_STATE_OF_CHARGE,
  SENSOR_STATE_OF_HEALTH,
  SENSOR_CYCLE_COUNT,
  SENSOR_CELL_COUNT,
  SENSOR_MIN_CELL_VOLTAGE,
  SENSOR_MAX_CELL_VOLTAGE,
  SENSOR_MIN_VOLTAGE_CELL,
  SENSOR_MAX_VOLTAGE_CELL,
  SENSOR_AVERAGE_CELL_VOLTAGE,
  SENSOR_DELTA_CELL_VOLTAGE,
  // status information
  SENSOR_PROTECTION_STATUS_1,
  SENSOR_PROTECTION_STATUS_2,
  SENSOR_SYSTEM_STATUS,
  SENSOR_CONFIGURATION_STATUS,
  SENSOR_FAULT_STATUS,
  SENSOR_BALANCING_STATUS,
  SENSOR_WARNING_STATUS_1,
  SENSOR_WARNING_STATUS_2,
  // arrays
  SENSOR_CELL_VOLTAGE_FIRST,
  SENSOR_CELL_VOLTAGE_LAST = SENSOR_CELL_VOLTAGE_FIRST + MAX_CELLS - 1,
  SENSOR_TEMPERATURE_FIRST,
  SENSOR_TEMPERATURE_LAST = SENSOR_TEMPERATURE_FIRST + MAX_TEMPS - 1,
  // settings, see pace_paceic_settings.h
  SENSOR_SETTING_FIRST,
  SENSOR_SETTING_LAST = SENSOR_SETTING_FIRST + SETTING_COUNT - 1,
  SENSOR_COUNT
};

// Writable on/off settings (switch platform)
enum PaceSwitchType : uint8_t {
  SWITCH_BUZZER = 0,
  SWITCH_LED_ALARM,
  SWITCH_CHARGE_CURRENT_LIMITER,
  SWITCH_LOW_GEAR,
  SWITCH_CHARGE_MOSFET,
  SWITCH_DISCHARGE_MOSFET,
  SWITCH_COUNT
};

using SettingListener = std::function<void(float)>;
using SwitchListener = std::function<void(bool)>;

struct PacePack {
  uint8_t address;
  sensor::Sensor *sensors[SENSOR_COUNT]{};
  std::vector<SettingListener> setting_listeners[SETTING_COUNT];
  std::vector<SwitchListener> switch_listeners[SWITCH_COUNT];
  // last settings payload per read command, base for read-modify-write
  std::map<uint8_t, std::vector<uint8_t>> setting_payloads;
  uint32_t errors{0};
  bool has_settings{false};
  uint8_t next_setting_command{0};
};

class PacePaceicComponent : public PollingComponent, public uart::UARTDevice {
 public:
  void set_protocol_version(uint8_t v) { this->protocol_version_ = v; }
  void set_request_throttle(uint32_t ms) { this->request_throttle_ = ms; }
  void set_response_timeout(uint32_t ms) { this->response_timeout_ = ms; }
  void set_flow_control_pin(GPIOPin *pin) { this->flow_control_pin_ = pin; }

  void add_sensor(uint8_t address, uint8_t type, sensor::Sensor *sens);
  void add_setting_listener(uint8_t address, uint8_t index, SettingListener listener);
  void add_switch_listener(uint8_t address, uint8_t type, SwitchListener listener);

  // Writes one setting (index in SETTING_FIELDS, value in display units) to a pack.
  // The rest of that settings group is taken from the last read, so the group must
  // have been read once. Returns false when the write cannot be queued.
  bool write_setting(uint8_t address, uint8_t index, float value);
  bool write_switch(uint8_t address, uint8_t type, bool on);

  void setup() override;
  void update() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  struct Request {
    uint8_t address;
    uint8_t cid2;
    bool write{false};
    std::vector<uint8_t> info{};   // write payload (reads build their own INFO)
    uint8_t reread_cid2{0};        // read issued after a successful write
  };

  PacePack *get_pack_(uint8_t address);
  void send_request_(const Request &req);
  void handle_frame_();
  void finish_request_();
  void handle_analog_(PacePack *pack, const uint8_t *info, size_t len);
  void handle_status_(PacePack *pack, const uint8_t *info, size_t len);
  void handle_setting_(PacePack *pack, uint8_t cid2, const uint8_t *info, size_t len);
  void publish_(PacePack *pack, uint8_t type, float value);
  void publish_switch_(PacePack *pack, uint8_t type, bool on);
  void queue_write_(const Request &req);

  uint8_t protocol_version_{0x25};
  uint32_t request_throttle_{100};
  uint32_t response_timeout_{1000};
  GPIOPin *flow_control_pin_{nullptr};

  std::vector<PacePack *> packs_;
  std::vector<Request> queue_;
  bool waiting_{false};
  Request current_{};
  uint32_t last_send_{0};
  uint32_t last_activity_{0};
  std::vector<uint8_t> rx_;
  std::vector<uint8_t> last_request_;
};

}  // namespace pace_paceic
}  // namespace esphome
