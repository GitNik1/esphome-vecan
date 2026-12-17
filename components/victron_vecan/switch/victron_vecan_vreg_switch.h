#pragma once

#include "esphome/core/component.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/victron_vecan/victron_vecan.h"

namespace esphome {
namespace victron_vecan {

// un8 on/off VREG (0 = off, 1 = on), e.g. 0x034D relay invert or 0x010E identify, or one bit of
// an un32 bit field (mask != 0), e.g. the Lynx settings 0x2103. A bit is written read-modify-write
// with the last value the BMS reported. The state follows what the BMS reports back after a write.
class VictronVecanVregSwitch : public switch_::Switch, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_register(uint16_t reg) { reg_ = reg; }
  void set_mask(uint32_t mask) { mask_ = mask; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  void write_state(bool state) override;
  void on_vreg(uint16_t vreg, const std::vector<uint8_t> &d);

  VictronVecan *parent_{nullptr};
  uint16_t reg_{0};
  uint32_t mask_{0};        // 0 = un8 0/1 register
  uint32_t last_value_{0};  // bit field as last reported by the BMS
  bool have_value_{false};
};

}  // namespace victron_vecan
}  // namespace esphome
