#pragma once

// PACE paceic 0x25 settings ("Parameter Setting" page of PbmsTools), read and written.
// One entry per value : command (CID2), byte offset in the payload, size, decoding.

#include <cstddef>
#include <cstdint>

namespace esphome {
namespace pace_paceic {

enum SettingDecode : uint8_t {
  DECODE_RAW,    // value as is
  DECODE_MILLI,  // value / 1000
  DECODE_DECI,   // value / 10 (100 ms steps -> s)
  DECODE_X25,    // value * 25 (25 ms / 25 us steps)
  DECODE_NEG,    // signed 16 bit, sign removed (discharge currents are stored negative)
  DECODE_TEMP,   // (value - 2730) / 10 -> degC
};

struct SettingField {
  uint8_t cid2;
  uint8_t offset;
  uint8_t size;
  SettingDecode decode;
};

static const uint8_t SETTING_COUNT = 53;

static const SettingField SETTING_FIELDS[SETTING_COUNT] = {
    {0xD1, 1, 2, DECODE_MILLI},  // cell_ov_alarm
    {0xD1, 3, 2, DECODE_MILLI},  // cell_ov_protection
    {0xD1, 5, 2, DECODE_MILLI},  // cell_ov_release
    {0xD1, 7, 1, DECODE_DECI},  // cell_ov_delay
    {0xD5, 1, 2, DECODE_MILLI},  // pack_ov_alarm
    {0xD5, 3, 2, DECODE_MILLI},  // pack_ov_protection
    {0xD5, 5, 2, DECODE_MILLI},  // pack_ov_release
    {0xD5, 7, 1, DECODE_DECI},  // pack_ov_delay
    {0xD3, 1, 2, DECODE_MILLI},  // cell_uv_alarm
    {0xD3, 3, 2, DECODE_MILLI},  // cell_uv_protection
    {0xD3, 5, 2, DECODE_MILLI},  // cell_uv_release
    {0xD3, 7, 1, DECODE_DECI},  // cell_uv_delay
    {0xD7, 1, 2, DECODE_MILLI},  // pack_uv_alarm
    {0xD7, 3, 2, DECODE_MILLI},  // pack_uv_protection
    {0xD7, 5, 2, DECODE_MILLI},  // pack_uv_release
    {0xD7, 7, 1, DECODE_DECI},  // pack_uv_delay
    {0xD9, 1, 2, DECODE_RAW},  // charge_oc_alarm
    {0xD9, 3, 2, DECODE_RAW},  // charge_oc_protection
    {0xD9, 5, 1, DECODE_DECI},  // charge_oc_delay
    {0xDB, 1, 2, DECODE_NEG},  // discharge_oc1_alarm
    {0xDB, 3, 2, DECODE_NEG},  // discharge_oc1_protection
    {0xDB, 5, 1, DECODE_DECI},  // discharge_oc1_delay
    {0xE3, 1, 1, DECODE_RAW},  // discharge_oc2_protection
    {0xE3, 2, 1, DECODE_X25},  // discharge_oc2_delay
    {0xE5, 0, 1, DECODE_X25},  // short_circuit_delay
    {0xB6, 0, 2, DECODE_MILLI},  // balance_threshold
    {0xB6, 2, 2, DECODE_MILLI},  // balance_delta
    {0xA0, 0, 2, DECODE_MILLI},  // sleep_cell_voltage
    {0xA0, 3, 1, DECODE_RAW},  // sleep_delay
    {0xAF, 0, 2, DECODE_MILLI},  // full_charge_voltage
    {0xAF, 2, 2, DECODE_MILLI},  // full_charge_current
    {0xAF, 4, 1, DECODE_RAW},  // low_soc_alarm
    {0xDD, 1, 2, DECODE_TEMP},  // charge_ot_alarm
    {0xDD, 3, 2, DECODE_TEMP},  // charge_ot_protection
    {0xDD, 5, 2, DECODE_TEMP},  // charge_ot_release
    {0xDD, 7, 2, DECODE_TEMP},  // discharge_ot_alarm
    {0xDD, 9, 2, DECODE_TEMP},  // discharge_ot_protection
    {0xDD, 11, 2, DECODE_TEMP},  // discharge_ot_release
    {0xDF, 1, 2, DECODE_TEMP},  // charge_ut_alarm
    {0xDF, 3, 2, DECODE_TEMP},  // charge_ut_protection
    {0xDF, 5, 2, DECODE_TEMP},  // charge_ut_release
    {0xDF, 7, 2, DECODE_TEMP},  // discharge_ut_alarm
    {0xDF, 9, 2, DECODE_TEMP},  // discharge_ut_protection
    {0xDF, 11, 2, DECODE_TEMP},  // discharge_ut_release
    {0xE1, 1, 2, DECODE_TEMP},  // mosfet_ot_alarm
    {0xE1, 3, 2, DECODE_TEMP},  // mosfet_ot_protection
    {0xE1, 5, 2, DECODE_TEMP},  // mosfet_ot_release
    {0xE7, 1, 2, DECODE_TEMP},  // environment_ut_alarm
    {0xE7, 3, 2, DECODE_TEMP},  // environment_ut_protection
    {0xE7, 5, 2, DECODE_TEMP},  // environment_ut_release
    {0xE7, 7, 2, DECODE_TEMP},  // environment_ot_alarm
    {0xE7, 9, 2, DECODE_TEMP},  // environment_ot_protection
    {0xE7, 11, 2, DECODE_TEMP},  // environment_ot_release
};

static const uint8_t SETTING_COMMAND_COUNT = 15;
static const uint8_t SETTING_COMMANDS[SETTING_COMMAND_COUNT] = {0xD1, 0xD5, 0xD3, 0xD7, 0xD9, 0xDB, 0xE3, 0xE5, 0xB6, 0xA0, 0xAF, 0xDD, 0xDF, 0xE1, 0xE7};

// Write command for each settings read command
static inline uint8_t setting_write_cid2(uint8_t read_cid2) {
  switch (read_cid2) {
    case 0xB6:
      return 0xB5;
    case 0xA0:
      return 0xA8;
    case 0xAF:
      return 0xAE;
    default:
      return read_cid2 - 1;  // D1->D0, D3->D2, ... E7->E6
  }
}

// Write payload length when it differs from the read (0xE3 answers 6 bytes, takes 3)
static inline size_t setting_write_length(uint8_t read_cid2, size_t read_length) {
  return read_cid2 == 0xE3 && read_length > 3 ? 3 : read_length;
}

}  // namespace pace_paceic
}  // namespace esphome
