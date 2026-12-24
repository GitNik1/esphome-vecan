#pragma once

#include "esphome/core/component.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/victron_vecan/victron_vecan.h"

namespace esphome {
namespace victron_vecan {

// One bit of a VREG bit field (e.g. 0x2100 BMS flags), or a field of `width` bits that is
// compared with on_value (e.g. the 2-bit Lynx alarm fields of 0x2107); with any_field the sensor
// is on when any field of that width equals on_value. Bits beyond the data length read as 0.
class VictronVecanVregBit : public binary_sensor::BinarySensor, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_register(uint16_t reg) { reg_ = reg; }
  void set_bit(uint8_t bit) { bit_ = bit; }
  void set_field(uint8_t width, uint8_t on_value, bool any_field) {
    width_ = width;
    on_value_ = on_value;
    any_field_ = any_field;
  }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  VictronVecan *parent_{nullptr};
  uint16_t reg_{0};
  uint8_t bit_{0};
  uint8_t width_{1};
  uint8_t on_value_{1};
  bool any_field_{false};
};

}  // namespace victron_vecan
}  // namespace esphome
