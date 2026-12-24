#include "victron_vecan_vreg_sensor.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.sensor";

void VictronVecanVregSensor::setup() {
  parent_->add_poll_register(reg_);
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) { this->on_vreg(vreg, d); });
  parent_->add_offline_listener([this]() { this->publish_state(NAN); });
  parent_->add_vreg_expired_listener(reg_, [this]() { publish_or_unknown(this, NAN); });
}

void VictronVecanVregSensor::on_vreg(uint16_t vreg, const std::vector<uint8_t> &d) {
  if (vreg != reg_) return;
  // The "not available" marker decodes to NAN
  publish_or_unknown(this, decode_vreg_value(d, type_, offset_) * multiplier_ + add_);
}

void VictronVecanVregSensor::dump_config() {
  LOG_SENSOR("", "Victron VE.CAN VREG Sensor", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X, type %u, offset %u, multiplier %g, add %g", reg_, (unsigned) type_,
                (unsigned) offset_, multiplier_, add_);
}

}  // namespace victron_vecan
}  // namespace esphome
