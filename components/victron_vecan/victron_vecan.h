#pragma once

#include "esphome/core/component.h"
#include "esphome/components/canbus/canbus.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"

namespace esphome {
namespace victron_vecan {

// NMEA2000 PGNs broadcast by Lynx Smart BMS
static const uint32_t PGN_PRODUCT_INFO    = 126996;  // Device name, firmware
static const uint32_t PGN_SWITCH_BANK     = 127501;  // Contactor, alarms
static const uint32_t PGN_DC_STATUS       = 127506;  // SoC, time remaining
static const uint32_t PGN_BATTERY_STATUS  = 127508;  // Voltage, current, temperature

// Victron proprietary VREG PGN (0xEF00)
static const uint32_t PGN_VREG            = 61184;

// NMEA2000 29-bit CAN ID helpers
// Bits 25-17: PGN (for PDU2), bits 7-0: source address
inline uint32_t pgn_from_can_id(uint32_t can_id) {
  uint32_t pf = (can_id >> 16) & 0xFF;
  if (pf < 240) {
    // PDU1: PGN has destination in byte, strip it
    return (can_id >> 8) & 0x1FF00;
  } else {
    // PDU2: PGN includes group extension
    return (can_id >> 8) & 0x1FFFF;
  }
}

class VictronVecan : public Component {
 public:
  void set_canbus(canbus::Canbus *canbus) { canbus_ = canbus; }

  // Sensors — PGN 127508: Battery Status
  void set_voltage_sensor(sensor::Sensor *s) { voltage_ = s; }
  void set_current_sensor(sensor::Sensor *s) { current_ = s; }
  void set_temperature_sensor(sensor::Sensor *s) { temperature_ = s; }

  // Sensors — PGN 127506: DC Detailed Status
  void set_soc_sensor(sensor::Sensor *s) { soc_ = s; }
  void set_time_to_go_sensor(sensor::Sensor *s) { time_to_go_ = s; }

  // Binary sensors — PGN 127501: Switch Bank Status
  void set_contactor_sensor(binary_sensor::BinarySensor *s) { contactor_ = s; }
  void set_alarm_sensor(binary_sensor::BinarySensor *s) { alarm_ = s; }
  void set_low_voltage_sensor(binary_sensor::BinarySensor *s) { low_voltage_ = s; }
  void set_high_voltage_sensor(binary_sensor::BinarySensor *s) { high_voltage_ = s; }

  // Text sensor — PGN 126996: Product Info
  void set_product_name_sensor(text_sensor::TextSensor *s) { product_name_ = s; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void on_frame(uint32_t can_id, bool rtr, std::vector<uint8_t> &data);

 protected:
  canbus::Canbus *canbus_{nullptr};

  sensor::Sensor *voltage_{nullptr};
  sensor::Sensor *current_{nullptr};
  sensor::Sensor *temperature_{nullptr};
  sensor::Sensor *soc_{nullptr};
  sensor::Sensor *time_to_go_{nullptr};

  binary_sensor::BinarySensor *contactor_{nullptr};
  binary_sensor::BinarySensor *alarm_{nullptr};
  binary_sensor::BinarySensor *low_voltage_{nullptr};
  binary_sensor::BinarySensor *high_voltage_{nullptr};

  text_sensor::TextSensor *product_name_{nullptr};

  void parse_battery_status(std::vector<uint8_t> &data);
  void parse_dc_detailed_status(std::vector<uint8_t> &data);
  void parse_switch_bank_status(std::vector<uint8_t> &data);
  void parse_product_info(std::vector<uint8_t> &data);

  // NMEA2000 multi-packet fast-packet reassembly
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
