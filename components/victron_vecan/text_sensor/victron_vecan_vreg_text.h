#pragma once

#include "esphome/core/component.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/victron_vecan/victron_vecan.h"

namespace esphome {
namespace victron_vecan {

enum VregTextType : uint8_t {
  TEXT_DEVICE_STATE = 0,  // 0x0201, device state as text
  TEXT_FIRMWARE,          // 0x0102, firmware version (BCD)
  TEXT_SERIAL,            // 0x010A, serial number (string32)
  TEXT_PRODUCT_ID,        // 0x0100, Victron product id as hex
  TEXT_BMS_ERROR,         // 0x2101, Lynx BMS error code as "#25 Pre-charge error"
  TEXT_BMS_STATE,         // 0x2102, Lynx BMS state ("Running", ...)
  TEXT_DEVICE_MODE,       // 0x0200, device mode ("On", "Off", ...)
  TEXT_ERROR_HISTORY,     // 0x2110 + 0x2115-0x2118, Lynx error n of the last four, with its age
  TEXT_FUSE_NAME,         // 0x2160-0x216F, user name of a Lynx distributor fuse
  TEXT_BMS_ALARMS,        // 0x2107, Lynx alarm bit field as hex
};

// VREG values shown as text, meanings from VE.Can-registers-public.pdf.
// Static values (firmware, serial, product id) are polled until received.
class VictronVecanVregText : public text_sensor::TextSensor, public Component {
 public:
  void set_parent(VictronVecan *parent) { parent_ = parent; }
  void set_type(VregTextType type) { type_ = type; }
  // error_history: 1-4 (1 = newest); fuse_name: 0-15 (4 * distributor + fuse - 1)
  void set_index(uint8_t index) { index_ = index; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }

 protected:
  uint16_t register_id_() const;
  bool is_static_() const {
    return type_ == TEXT_FIRMWARE || type_ == TEXT_SERIAL || type_ == TEXT_PRODUCT_ID || type_ == TEXT_FUSE_NAME;
  }
  // strings (fast packet) are never requested in a group, see add_poll_register()
  bool is_string_() const { return type_ == TEXT_SERIAL || type_ == TEXT_FUSE_NAME; }
  void publish_error_history_();
  void on_vreg(uint16_t vreg, const std::vector<uint8_t> &d);
  void publish_if_changed_(const std::string &value);

  VictronVecan *parent_{nullptr};
  VregTextType type_{TEXT_DEVICE_STATE};
  uint8_t index_{0};
  // error_history: latest values of 0x2110 (code), 0x2115+n (time) and 0x0120 (uptime)
  int16_t error_code_{-1};
  uint32_t error_time_{0xFFFFFFFF};
  uint32_t uptime_{0xFFFFFFFF};
  std::string last_;
};

}  // namespace victron_vecan
}  // namespace esphome
