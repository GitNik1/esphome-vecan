#pragma once

#include "esphome/core/component.h"
#include "esphome/components/button/button.h"
#include "esphome/components/victron_vecan/victron_vecan.h"

namespace esphome {
namespace victron_vecan {

// Sends a VREG command without payload (e.g. 0x1030 clear history) to the BMS
// and logs the device's acknowledgement.
class VictronVecanCommandButton : public button::Button, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_register(uint16_t reg) { reg_ = reg; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  void press_action() override;

  VictronVecan *parent_{nullptr};
  uint16_t reg_{0};
};

}  // namespace victron_vecan
}  // namespace esphome
