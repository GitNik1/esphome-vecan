#include "victron_vecan_vreg_select.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.select";

void VictronVecanVregSelect::setup() {
  parent_->add_poll_register(reg_);
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) { this->on_vreg(vreg, d); });
  parent_->add_offline_listener([this]() { last_value_ = -1; });
}

void VictronVecanVregSelect::publish_value_(uint8_t value) {
  last_value_ = value;
  for (size_t i = 0; i < values_.size(); i++) {
    if (values_[i] == value) {
      auto option = this->at(i);
      if (option.has_value()) this->publish_state(*option);
      return;
    }
  }
  ESP_LOGW(TAG, "VREG 0x%04X has value %u, which is not one of the options", reg_, (unsigned) value);
}

void VictronVecanVregSelect::control(const std::string &value) {
  auto index = this->index_of(value);
  if (!index.has_value() || *index >= values_.size()) return;
  if (!parent_->is_bms_online() || !parent_->write_vreg(reg_, values_[*index], write_len_)) {
    ESP_LOGW(TAG, "VREG 0x%04X not written (BMS offline or address unknown)", reg_);
    if (last_value_ >= 0) publish_value_((uint8_t) last_value_);  // revert the UI
  }
  // The new state is published when the BMS broadcasts the register back.
}

void VictronVecanVregSelect::on_vreg(uint16_t vreg, const std::vector<uint8_t> &d) {
  if (vreg == reg_ && d.size() >= 5) {
    if (d[4] != 0xFF) publish_value_(d[4]);
    return;
  }
  if (vreg == VREG_CMD_ACK && d.size() >= 8 && le16(d, 4) == reg_ && le16(d, 6) >= 0x8000) {
    ESP_LOGW(TAG, "BMS rejected VREG 0x%04X: 0x%04X (%s)", reg_, le16(d, 6), vack_code_text(le16(d, 6)));
    if (last_value_ >= 0) publish_value_((uint8_t) last_value_);  // revert the UI
  }
}

void VictronVecanVregSelect::dump_config() {
  LOG_SELECT("", "Victron VE.CAN VREG Select", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X, %u options", reg_, (unsigned) values_.size());
}

}  // namespace victron_vecan
}  // namespace esphome
