#include "victron_vecan_fuse_name_text.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.text";

void VictronVecanFuseNameText::setup() {
  parent_->add_poll_register(reg_(), true);  // string: never in a group request
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) { this->on_vreg(vreg, d); });
  parent_->add_offline_listener([this]() { parent_->add_poll_register(reg_(), true); });
}

void VictronVecanFuseNameText::control(const std::string &value) {
  if (!parent_->is_bms_online() || !parent_->write_vreg_string(reg_(), value)) {
    ESP_LOGW(TAG, "Fuse name 0x%04X not written (BMS offline or address unknown)", reg_());
    if (this->has_state()) this->publish_state(this->state);  // revert the UI
    return;
  }
  // Read the name back; the state follows what the BMS reports.
  parent_->add_poll_register(reg_(), true);
}

void VictronVecanFuseNameText::on_vreg(uint16_t vreg, const std::vector<uint8_t> &d) {
  if (vreg == reg_() && d.size() >= 4) {
    std::string name = d.size() > 4 ? n2k_string(d, 4, d.size() - 4) : "";
    parent_->stop_polling(vreg);
    this->publish_state(name);
    return;
  }
  if (vreg == VREG_CMD_ACK && d.size() >= 8 && le16(d, 4) == reg_() && le16(d, 6) >= 0x8000) {
    ESP_LOGW(TAG, "BMS rejected fuse name 0x%04X: 0x%04X (%s)", reg_(), le16(d, 6), vack_code_text(le16(d, 6)));
    if (this->has_state()) this->publish_state(this->state);
  }
}

void VictronVecanFuseNameText::dump_config() {
  LOG_TEXT("", "Victron VE.CAN Fuse Name", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X", reg_());
}

}  // namespace victron_vecan
}  // namespace esphome
