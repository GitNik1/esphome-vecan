#include "victron_vecan_vreg_number.h"
#include "esphome/core/log.h"

#include <cmath>

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.number";

void VictronVecanVregNumber::setup() {
  parent_->add_poll_register(reg_);
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) { this->on_vreg(vreg, d); });
  parent_->add_offline_listener([this]() { this->publish_state(NAN); });
  parent_->add_vreg_expired_listener(reg_, [this]() { this->publish_state(NAN); });
}

void VictronVecanVregNumber::control(float value) {
  // Raw value as the register stores it, limited to the data type's range
  double raw = std::round(((double) value - (double) add_) / (double) multiplier_);
  if (is_off_value_(value)) raw = 0;
  double lo = 0, hi = 0;
  switch (type_) {
    case VREG_UN8: hi = 0xFE; break;
    case VREG_UN16: hi = 0xFFFE; break;
    case VREG_SN16: lo = -32768; hi = 32766; break;
    case VREG_UN32: hi = 4294967294.0; break;
    case VREG_SN32: lo = -2147483648.0; hi = 2147483646.0; break;
  }
  if (raw < lo || raw > hi) {
    ESP_LOGW(TAG, "Value %g out of range for VREG 0x%04X", value, reg_);
    if (this->has_state()) this->publish_state(this->state);
    return;
  }
  uint32_t encoded = (type_ == VREG_SN16 || type_ == VREG_SN32) ? (uint32_t) (int32_t) raw : (uint32_t) raw;
  if (!parent_->is_bms_online() || !parent_->write_vreg(reg_, encoded, vreg_type_size(type_))) {
    if (this->has_state()) this->publish_state(this->state);  // revert the UI
  }
  // The new value is published when the BMS broadcasts the register back.
}

void VictronVecanVregNumber::on_vreg(uint16_t vreg, const std::vector<uint8_t> &d) {
  if (vreg == reg_) {
    float v = decode_vreg_value(d, type_);
    // NAN = "not available": unknown, published once
    if (!std::isnan(v) || (this->has_state() && !std::isnan(this->state)))
      this->publish_state(v == 0 && !std::isnan(off_value_) ? off_value_ : v * multiplier_ + add_);
    return;
  }
  if (vreg == VREG_CMD_ACK && d.size() >= 8 && le16(d, 4) == reg_ && le16(d, 6) >= 0x8000) {
    ESP_LOGW(TAG, "BMS rejected VREG 0x%04X: 0x%04X (%s)", reg_, le16(d, 6), vack_code_text(le16(d, 6)));
    if (this->has_state()) this->publish_state(this->state);  // revert the UI
  }
}

void VictronVecanVregNumber::dump_config() {
  LOG_NUMBER("", "Victron VE.CAN VREG Number", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X, type %u, multiplier %g, add %g", reg_, (unsigned) type_, multiplier_, add_);
}

}  // namespace victron_vecan
}  // namespace esphome
