#include "victron_vecan_vreg_switch.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.switch";

void VictronVecanVregSwitch::setup() {
  parent_->add_poll_register(reg_);
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) { this->on_vreg(vreg, d); });
}

void VictronVecanVregSwitch::write_state(bool state) {
  if (mask_ != 0 && !have_value_) {
    // Without the current bit field the other bits would be overwritten
    ESP_LOGW(TAG, "VREG 0x%04X not written: current value not received yet", reg_);
    if (this->has_state()) this->publish_state(this->state);
    return;
  }
  bool ok;
  if (mask_ != 0) {
    ok = parent_->is_bms_online() && parent_->write_vreg(reg_, set_bits(last_value_, mask_, state), 4);
  } else {
    ok = parent_->is_bms_online() && parent_->write_vreg(reg_, state ? 1 : 0, 1);
  }
  if (!ok) {
    ESP_LOGW(TAG, "VREG 0x%04X not written (BMS offline or address unknown)", reg_);
    if (this->has_state()) this->publish_state(this->state);  // revert the UI
  }
  // The new state is published when the BMS broadcasts the register back.
}

void VictronVecanVregSwitch::on_vreg(uint16_t vreg, const std::vector<uint8_t> &d) {
  if (vreg == reg_ && d.size() >= 5) {
    if (mask_ != 0) {
      if (d.size() < 8) return;
      last_value_ = le32(d, 4);
      have_value_ = true;
      this->publish_state((last_value_ & mask_) != 0);
    } else if (d[4] <= 1) {
      this->publish_state(d[4] == 1);
    }
    return;
  }
  if (vreg == VREG_CMD_ACK && d.size() >= 8 && le16(d, 4) == reg_ && le16(d, 6) >= 0x8000) {
    ESP_LOGW(TAG, "BMS rejected VREG 0x%04X: 0x%04X (%s)", reg_, le16(d, 6), vack_code_text(le16(d, 6)));
    if (this->has_state()) this->publish_state(this->state);  // revert the UI
  }
}

void VictronVecanVregSwitch::dump_config() {
  LOG_SWITCH("", "Victron VE.CAN VREG Switch", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X", reg_);
  if (mask_ != 0) ESP_LOGCONFIG(TAG, "  Bit mask: 0x%08X", (unsigned) mask_);
}

}  // namespace victron_vecan
}  // namespace esphome
