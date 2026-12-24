#include "victron_vecan_vreg_bit.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.binary_sensor";

void VictronVecanVregBit::setup() {
  parent_->add_poll_register(reg_);
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) {
    if (vreg != reg_ || d.size() < 5) return;
    uint32_t value = 0;
    for (size_t i = 4; i < d.size() && i < 8; i++) value |= (uint32_t) d[i] << (8 * (i - 4));
    this->publish_state(field_match(value, bit_, width_, on_value_, any_field_));
  });
  parent_->add_offline_listener([this]() { this->invalidate_state(); });
  parent_->add_vreg_expired_listener(reg_, [this]() { this->invalidate_state(); });
}

void VictronVecanVregBit::dump_config() {
  LOG_BINARY_SENSOR("", "Victron VE.CAN VREG Bit", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X, bit %u, width %u, on value %u%s", reg_, (unsigned) bit_,
                (unsigned) width_, (unsigned) on_value_, any_field_ ? ", any field" : "");
}

}  // namespace victron_vecan
}  // namespace esphome
