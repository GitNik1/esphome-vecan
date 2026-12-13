#include "victron_vecan_state_text.h"
#include "esphome/core/log.h"

#include <cstdio>

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.text_sensor";

static const char *device_state_name(uint8_t state) {
  switch (state) {
    case 0x00: return "Off";
    case 0x01: return "Low Power Mode";
    case 0x02: return "Fault";
    case 0x03: return "Bulk";
    case 0x04: return "Absorption";
    case 0x05: return "Float";
    case 0x06: return "Storage";
    case 0x07: return "Equalize";
    case 0x08: return "Passthru";
    case 0x09: return "Inverting";
    case 0x0A: return "Assisting";
    case 0x0B: return "Power Supply Mode";
    case 0xF5: return "Wake-up";
    case 0xF6: return "Repeated Absorption";
    case 0xF7: return "Automatic Equalize";
    case 0xF8: return "BatterySafe";
    case 0xF9: return "Load Detect";
    case 0xFA: return "Blocked";
    case 0xFB: return "Test Mode";
    case 0xFC: return "External Control";
    default: return nullptr;
  }
}

void VictronVecanDeviceStateText::setup() {
  parent_->add_poll_register(VREG_DEVICE_STATE);
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) {
    if (vreg != VREG_DEVICE_STATE || d.size() < 5) return;
    uint8_t state = d[4];
    if (state == 0xFF) return;  // not available
    if (state == last_) return;
    last_ = state;
    const char *name = device_state_name(state);
    if (name != nullptr) {
      this->publish_state(name);
    } else {
      char buf[16];
      snprintf(buf, sizeof(buf), "Unknown (0x%02X)", state);
      this->publish_state(buf);
    }
  });
  parent_->add_offline_listener([this]() {
    last_ = -1;
    this->publish_state("Offline");
  });
}

void VictronVecanDeviceStateText::dump_config() { LOG_TEXT_SENSOR("", "Victron VE.CAN Device State", this); }

}  // namespace victron_vecan
}  // namespace esphome
