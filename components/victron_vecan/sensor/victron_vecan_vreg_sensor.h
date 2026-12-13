#pragma once

#include "esphome/core/component.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/victron_vecan/victron_vecan.h"
#include "esphome/components/victron_vecan/vecan_codec.h"

namespace esphome {
namespace victron_vecan {

// Generic VREG sensor: polls one register and publishes value * multiplier.
// value_offset selects a field inside multi-field registers (e.g. 0x0385: min at 0, max at 2).
class VictronVecanVregSensor : public sensor::Sensor, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_register(uint16_t reg) { reg_ = reg; }
  void set_data_type(VregDataType type) { type_ = type; }
  void set_multiplier(float multiplier) { multiplier_ = multiplier; }
  void set_value_offset(uint8_t offset) { offset_ = offset; }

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
};

}  // namespace victron_vecan
}  // namespace esphome
