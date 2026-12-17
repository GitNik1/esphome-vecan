#pragma once

#include "esphome/core/component.h"
#include "esphome/components/select/select.h"
#include "esphome/components/victron_vecan/victron_vecan.h"

#include <vector>

namespace esphome {
namespace victron_vecan {

// un8 enum VREG (e.g. 0x034F relay mode) as a select. Option i of the select
// corresponds to values_[i]. The state shown is the one the BMS reports back.
class VictronVecanVregSelect : public select::Select, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_register(uint16_t reg) { reg_ = reg; }
  void set_values(const std::vector<uint8_t> &values) { values_ = values; }
  void set_write_length(uint8_t len) { write_len_ = len; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  void control(const std::string &value) override;
  void on_vreg(uint16_t vreg, const std::vector<uint8_t> &d);
  void publish_value_(uint8_t value);

  VictronVecan *parent_{nullptr};
  uint16_t reg_{0};
  std::vector<uint8_t> values_;
  int last_value_{-1};
  uint8_t write_len_{1};
};

}  // namespace victron_vecan
}  // namespace esphome
