#include "victron_vecan_command_button.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.button";

void VictronVecanCommandButton::setup() {
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) {
    if (vreg != VREG_CMD_ACK || d.size() < 8 || le16(d, 4) != reg_) return;
    uint16_t code = le16(d, 6);
    if (code < 0x8000) {
      ESP_LOGI(TAG, "Command 0x%04X acknowledged (0x%04X)", reg_, code);
    } else {
      ESP_LOGW(TAG, "Command 0x%04X rejected: 0x%04X (%s)", reg_, code, vack_code_text(code));
    }
  });
}

void VictronVecanCommandButton::press_action() {
  if (!parent_->is_bms_online()) {
    ESP_LOGW(TAG, "BMS offline, command 0x%04X not sent", reg_);
    return;
  }
  ESP_LOGI(TAG, "Sending command 0x%04X", reg_);
  parent_->write_vreg(reg_, 0, 0);
}

void VictronVecanCommandButton::dump_config() {
  LOG_BUTTON("", "Victron VE.CAN Command", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X", reg_);
}

}  // namespace victron_vecan
}  // namespace esphome
