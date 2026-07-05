#pragma once

#include "esphome/core/component.h"
#include "esphome/core/automation.h"
#include "esphome/components/canbus/canbus.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include <map>
#include <vector>

namespace esphome {
namespace victron_vecan {

// NMEA2000 PGNs broadcast by Lynx Smart BMS
static const uint32_t PGN_PRODUCT_INFO    = 126996;
static const uint32_t PGN_SWITCH_BANK     = 127501;
static const uint32_t PGN_DC_STATUS       = 127506;
static const uint32_t PGN_BATTERY_STATUS  = 127508;

// Victron proprietary VREG PGN (0xEF00 = 61184)
static const uint32_t PGN_VREG = 61184;

// VREG manufacturer signature
static const uint8_t VREG_MFR_LOW  = 0x66;
static const uint8_t VREG_MFR_HIGH = 0x99;
static const uint8_t VREG_CMD_READ = 0x01;

// CAN source address used by this component on the bus
static const uint8_t VECAN_SRC_ADDR    = 0x40;
static const uint8_t VECAN_BROADCAST   = 0xFF;

// Public VREG register IDs (VE.Can-registers-public.pdf)
static const uint16_t VREG_DEVICE_STATE  = 0x0201;
static const uint16_t VREG_TIME_TO_GO    = 0x0FFE;
static const uint16_t VREG_SOC          = 0x0FFF;
static const uint16_t VREG_CAPACITY     = 0x1000;
static const uint16_t VREG_CHARGED_V    = 0x1001;

// Lynx BMS specific (community reverse-engineered, unconfirmed)
static const uint16_t VREG_MIN_CELL_V       = 0x0305;
static const uint16_t VREG_MAX_CELL_V       = 0x0306;
static const uint16_t VREG_ALLOW_CHARGE     = 0x2027;
static const uint16_t VREG_ALLOW_DISCHARGE  = 0x2028;

// NMEA2000 29-bit CAN ID helpers
inline uint32_t pgn_from_can_id(uint32_t can_id) {
  uint32_t pf = (can_id >> 16) & 0xFF;
  if (pf < 240) {
    return (can_id >> 8) & 0x1FF00;
  } else {
    return (can_id >> 8) & 0x1FFFF;
  }
}

inline uint8_t src_from_can_id(uint32_t can_id) { return can_id & 0xFF; }

class VictronVecan;

// Bridges CanbusTrigger → VictronVecan::on_frame without YAML automation
class VictronVecanFrameAction : public Action<std::vector<uint8_t>, uint32_t, bool> {
 public:
  explicit VictronVecanFrameAction(VictronVecan *parent) : parent_(parent) {}
  void play(const std::vector<uint8_t> &data, const uint32_t &can_id, const bool &rtr) override;

 protected:
  VictronVecan *parent_;
};

class VictronVecan : public PollingComponent {
 public:
  VictronVecan() : PollingComponent(10000) {}

  void set_canbus(canbus::Canbus *canbus) { canbus_ = canbus; }
  void set_vreg_poll_interval(uint32_t ms) { set_update_interval(ms); }

  // Sensors — PGN 127508: Battery Status
  void set_voltage_sensor(sensor::Sensor *s)     { voltage_ = s; }
  void set_current_sensor(sensor::Sensor *s)     { current_ = s; }
  void set_temperature_sensor(sensor::Sensor *s) { temperature_ = s; }

  // Sensors — PGN 127506: DC Detailed Status
  void set_soc_sensor(sensor::Sensor *s)         { soc_ = s; }
  void set_time_to_go_sensor(sensor::Sensor *s)  { time_to_go_ = s; }

  // VREG sensors (override / complement PGN values)
  void set_soc_vreg_sensor(sensor::Sensor *s)         { soc_vreg_ = s; }
  void set_time_to_go_vreg_sensor(sensor::Sensor *s)  { ttg_vreg_ = s; }
  void set_min_cell_voltage_sensor(sensor::Sensor *s) { min_cell_v_ = s; }
  void set_max_cell_voltage_sensor(sensor::Sensor *s) { max_cell_v_ = s; }

  // Binary sensors — PGN 127501: Switch Bank Status
  void set_contactor_sensor(binary_sensor::BinarySensor *s)    { contactor_ = s; }
  void set_alarm_sensor(binary_sensor::BinarySensor *s)        { alarm_ = s; }
  void set_low_voltage_sensor(binary_sensor::BinarySensor *s)  { low_voltage_ = s; }
  void set_high_voltage_sensor(binary_sensor::BinarySensor *s) { high_voltage_ = s; }

  // VREG binary sensors
  void set_allow_charge_sensor(binary_sensor::BinarySensor *s)    { allow_charge_ = s; }
  void set_allow_discharge_sensor(binary_sensor::BinarySensor *s) { allow_discharge_ = s; }

  // Text sensor — PGN 126996: Product Info
  void set_product_name_sensor(text_sensor::TextSensor *s) { product_name_ = s; }

  void setup() override;
  void update() override;  // PollingComponent: sends VREG requests
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void on_frame(uint32_t can_id, bool rtr, std::vector<uint8_t> &data);

 protected:
  canbus::Canbus *canbus_{nullptr};

  // PGN sensors
  sensor::Sensor *voltage_{nullptr};
  sensor::Sensor *current_{nullptr};
  sensor::Sensor *temperature_{nullptr};
  sensor::Sensor *soc_{nullptr};
  sensor::Sensor *time_to_go_{nullptr};

  // VREG sensors
  sensor::Sensor *soc_vreg_{nullptr};
  sensor::Sensor *ttg_vreg_{nullptr};
  sensor::Sensor *min_cell_v_{nullptr};
  sensor::Sensor *max_cell_v_{nullptr};

  // PGN binary sensors
  binary_sensor::BinarySensor *contactor_{nullptr};
  binary_sensor::BinarySensor *alarm_{nullptr};
  binary_sensor::BinarySensor *low_voltage_{nullptr};
  binary_sensor::BinarySensor *high_voltage_{nullptr};

  // VREG binary sensors
  binary_sensor::BinarySensor *allow_charge_{nullptr};
  binary_sensor::BinarySensor *allow_discharge_{nullptr};

  text_sensor::TextSensor *product_name_{nullptr};

  // Source address of the BMS on the bus (discovered from incoming frames)
  uint8_t bms_src_addr_{VECAN_BROADCAST};

  // VREG request queue — polled one-by-one per update() cycle
  std::vector<uint16_t> vreg_poll_list_;
  size_t vreg_poll_index_{0};

  void send_vreg_request(uint8_t dest, uint16_t vreg_id);
  void parse_vreg_response(uint8_t src, std::vector<uint8_t> &data);

  void parse_battery_status(std::vector<uint8_t> &data);
  void parse_dc_detailed_status(std::vector<uint8_t> &data);
  void parse_switch_bank_status(std::vector<uint8_t> &data);
  void parse_product_info(std::vector<uint8_t> &data);

  // NMEA2000 fast-packet reassembly
  struct FastPacket {
    uint8_t sequence_id{0xFF};
    uint8_t total_frames{0};
    uint8_t received_frames{0};
    std::vector<uint8_t> data;
  };
  std::map<uint32_t, FastPacket> fast_packets_;
  bool reassemble_fast_packet(uint32_t pgn, std::vector<uint8_t> &frame, std::vector<uint8_t> &out);
};

}  // namespace victron_vecan
}  // namespace esphome
