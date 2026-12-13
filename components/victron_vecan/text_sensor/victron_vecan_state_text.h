#pragma once

#include "esphome/core/component.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/victron_vecan/victron_vecan.h"

namespace esphome {
namespace victron_vecan {

// Device state (VREG 0x0201) as text, values from VE.Can-registers-public.pdf.
class VictronVecanDeviceStateText : public text_sensor::TextSensor, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  VictronVecan *parent_{nullptr};
  int last_{-1};
};

}  // namespace victron_vecan
}  // namespace esphome
