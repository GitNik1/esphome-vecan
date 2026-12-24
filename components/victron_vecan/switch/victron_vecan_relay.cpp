#include "victron_vecan_relay.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan.relay";

void VictronVecanRelaySwitch::setup() {
  parent_->add_poll_register(VREG_RELAY_MODE);
  parent_->add_poll_register(VREG_RELAY_CONTROL);
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) { this->on_vreg(vreg, d); });
}

void VictronVecanRelaySwitch::write_state(bool state) {
  if (!parent_->is_bms_online()) {
    ESP_LOGW(TAG, "BMS offline, relay not switched");
    if (this->has_state()) this->publish_state(this->state);  // revert the UI to the last known state
    return;
  }

  // Relay control is only applicable in remote mode (2)
  if (state && force_remote_mode_ && relay_mode_ != RELAY_MODE_REMOTE) {
    ESP_LOGI(TAG, "Setting BMS relay mode to remote control (was %d)", relay_mode_);
    if (!parent_->write_vreg(VREG_RELAY_MODE, RELAY_MODE_REMOTE, 1)) {
      if (this->has_state()) this->publish_state(this->state);
      return;
    }
  }
  if (!parent_->write_vreg(VREG_RELAY_CONTROL, state ? 1 : 0, 1)) {
    if (this->has_state()) this->publish_state(this->state);
  }
  // The new state is published when the BMS broadcasts 0x034E back.
}

void VictronVecanRelaySwitch::on_vreg(uint16_t vreg, const std::vector<uint8_t> &d) {
  if (d.size() < 5) return;
  switch (vreg) {
    case VREG_RELAY_CONTROL:
      if (d[4] <= 1) this->publish_state(d[4] == 1);
      break;

    case VREG_RELAY_MODE:
      if (relay_mode_ != d[4]) {
        relay_mode_ = d[4];
        ESP_LOGI(TAG, "BMS relay mode: %d%s", relay_mode_, relay_mode_ == RELAY_MODE_REMOTE ? " (remote)" : "");
      }
      break;

    case VREG_CMD_ACK: {
      if (d.size() < 8) break;
      uint16_t reg = (uint16_t) d[4] | ((uint16_t) d[5] << 8);
      if (reg != VREG_RELAY_CONTROL && reg != VREG_RELAY_MODE) break;
      uint16_t code = (uint16_t) d[6] | ((uint16_t) d[7] << 8);
      if (code < 0x8000) break;  // ACK
      ESP_LOGW(TAG, "BMS rejected relay register 0x%04X: 0x%04X (%s)", reg, code, vack_code_text(code));
      if (this->has_state()) this->publish_state(this->state);  // revert the UI
      break;
    }

    default:
      break;
  }
}

void VictronVecanRelaySwitch::dump_config() {
  LOG_SWITCH("", "Victron VE.CAN BMS Relay", this);
  ESP_LOGCONFIG(TAG, "  Force remote mode: %s", YESNO(force_remote_mode_));
}

}  // namespace victron_vecan
}  // namespace esphome
