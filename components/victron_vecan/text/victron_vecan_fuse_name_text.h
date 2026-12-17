#pragma once

#include "esphome/core/component.h"
#include "esphome/components/text/text.h"
#include "esphome/components/victron_vecan/victron_vecan.h"

namespace esphome {
namespace victron_vecan {

// Writable name of a Lynx distributor fuse (string register 0x2160 + index). Read like the
// fuse_name text_sensor (polled on its own until it arrives); a write sends the name as a VREG
// frame (up to 4 characters) or a VREG fast packet, then reads it back. Empty = fuse not in use.
class VictronVecanFuseNameText : public text::Text, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_index(uint8_t index) { index_ = index; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  void control(const std::string &value) override;
  void on_vreg(uint16_t vreg, const std::vector<uint8_t> &d);
  uint16_t reg_() const { return VREG_FUSE_NAME_BASE + index_; }

  VictronVecan *parent_{nullptr};
  uint8_t index_{0};
};

}  // namespace victron_vecan
}  // namespace esphome
