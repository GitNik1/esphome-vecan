#pragma once

#include "esphome/core/component.h"
#include "esphome/components/number/number.h"
#include "esphome/components/victron_vecan/victron_vecan.h"
#include "esphome/components/victron_vecan/vecan_codec.h"

#include <cmath>

namespace esphome {
namespace victron_vecan {

// Writable VREG setting. The value shown is always the one the BMS reports
// back (broadcast after a write, and in every poll cycle), never the request.
class VictronVecanVregNumber : public number::Number, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_register(uint16_t reg) { reg_ = reg; }
  void set_data_type(VregDataType type) { type_ = type; }
  void set_multiplier(float multiplier) { multiplier_ = multiplier; }
  // Added after the multiplier (e.g. -273.15 for registers in 0.01 K shown in °C)
  void set_add(float add) { add_ = add; }

  // Value shown and entered for the raw value 0 = disabled (NAN = no such value)
  void set_off_value(float off_value) { off_value_ = off_value; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  void control(float value) override;
  bool is_off_value_(float value) const { return std::fabs(value - off_value_) < 0.001f; }
  void on_vreg(uint16_t vreg, const std::vector<uint8_t> &d);

  VictronVecan *parent_{nullptr};
  uint16_t reg_{0};
  VregDataType type_{VREG_UN16};
  float multiplier_{1.0f};
  float add_{0.0f};
  float off_value_{NAN};
};

}  // namespace victron_vecan
}  // namespace esphome
