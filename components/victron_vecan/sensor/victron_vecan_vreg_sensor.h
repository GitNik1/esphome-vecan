#pragma once

#include "esphome/core/component.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/victron_vecan/victron_vecan.h"
#include "esphome/components/victron_vecan/vecan_codec.h"

namespace esphome {
namespace victron_vecan {

// Generic VREG sensor: polls one register and publishes value * multiplier.
// value_offset selects a field inside multi-field registers (e.g. 0x0380: one un8 field each at 0..3).
class VictronVecanVregSensor : public sensor::Sensor, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_register(uint16_t reg) { reg_ = reg; }
  void set_data_type(VregDataType type) { type_ = type; }
  void set_multiplier(float multiplier) { multiplier_ = multiplier; }
  void set_value_offset(uint8_t offset) { offset_ = offset; }
  // Added after the multiplier (e.g. -273.15 for registers in 0.01 K shown in °C)
  void set_add(float add) { add_ = add; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  void on_vreg(uint16_t vreg, const std::vector<uint8_t> &d);

  VictronVecan *parent_{nullptr};
  uint16_t reg_{0};
  VregDataType type_{VREG_UN16};
  float multiplier_{1.0f};
  uint8_t offset_{0};
  float add_{0.0f};
};

}  // namespace victron_vecan
}  // namespace esphome
