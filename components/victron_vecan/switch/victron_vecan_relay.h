#pragma once

#include "esphome/core/component.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/victron_vecan/victron_vecan.h"

namespace esphome {
namespace victron_vecan {

// BMS programmable relay via VREG 0x034E (control) / 0x034F (mode).
// The switch state follows what the BMS reports, not what was requested:
// a write is answered by a broadcast of the new value (or a NACK).
class VictronVecanRelaySwitch : public switch_::Switch, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_force_remote_mode(bool force) { force_remote_mode_ = force; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  void write_state(bool state) override;
  void on_vreg(uint16_t vreg, const std::vector<uint8_t> &d);

  VictronVecan *parent_{nullptr};
  bool force_remote_mode_{true};
  int relay_mode_{-1};  // last mode reported by the BMS, -1 = unknown
};

}  // namespace victron_vecan
}  // namespace esphome
