#include "victron_vecan_vreg_text.h"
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

uint16_t VictronVecanVregText::register_id_() const {
  switch (type_) {
    case TEXT_FIRMWARE: return VREG_FIRMWARE_VERSION;
    case TEXT_SERIAL: return VREG_SERIAL_NUMBER;
    case TEXT_PRODUCT_ID: return VREG_PRODUCT_ID;
    case TEXT_BMS_ERROR: return VREG_BMS_ERROR;
    case TEXT_BMS_STATE: return VREG_BMS_STATE;
    case TEXT_DEVICE_MODE: return VREG_DEVICE_MODE;
    case TEXT_ERROR_HISTORY: return VREG_BMS_ERROR_HISTORY;
    case TEXT_FUSE_NAME: return VREG_FUSE_NAME_BASE + index_;
    case TEXT_BMS_ALARMS: return VREG_BMS_ALARMS;
    default: return VREG_DEVICE_STATE;
  }
}

void VictronVecanVregText::setup() {
  parent_->add_poll_register(register_id_(), is_string_());
  if (type_ == TEXT_ERROR_HISTORY) {
    parent_->add_poll_register(VREG_BMS_ERROR_TIME_1 + index_ - 1);
    parent_->add_poll_register(VREG_UPTIME);  // a Lynx broadcasts it, then it is not requested
  }
  parent_->add_vreg_listener([this](uint16_t vreg, const std::vector<uint8_t> &d) { this->on_vreg(vreg, d); });
  parent_->add_offline_listener([this]() {
    last_.clear();
    error_code_ = -1;
    error_time_ = uptime_ = 0xFFFFFFFF;
    if (is_static_()) {
      parent_->add_poll_register(register_id_(), is_string_());  // may be another device after reconnect
      this->publish_state("");
    } else {
      this->publish_state("Offline");
    }
  });
  parent_->add_vreg_expired_listener(register_id_(), [this]() {
    error_code_ = -1;
    publish_if_changed_("");
  });
}

void VictronVecanVregText::publish_if_changed_(const std::string &value) {
  if (this->has_state() && value == last_) return;
  last_ = value;
  this->publish_state(value);
}

void VictronVecanVregText::publish_error_history_() {
  if (error_code_ < 0) return;
  publish_if_changed_(format_lynx_error_history((uint8_t) error_code_, error_time_, uptime_));
}

void VictronVecanVregText::on_vreg(uint16_t vreg, const std::vector<uint8_t> &d) {
  if (type_ == TEXT_ERROR_HISTORY) {
    // code byte n of 0x2110, time stamp 0x2115 + n - 1, current uptime 0x0120 (all un32)
    if (d.size() < 8) return;
    uint32_t v = (uint32_t) d[4] | ((uint32_t) d[5] << 8) | ((uint32_t) d[6] << 16) | ((uint32_t) d[7] << 24);
    if (vreg == VREG_BMS_ERROR_HISTORY) {
      uint8_t code = d[4 + index_ - 1];
      if (code == 0xFF) return;  // not available
      error_code_ = code;
    } else if (vreg == VREG_BMS_ERROR_TIME_1 + index_ - 1) {
      error_time_ = v;
    } else if (vreg == VREG_UPTIME) {
      uptime_ = v;
    } else {
      return;
    }
    publish_error_history_();
    return;
  }
  if (vreg != register_id_()) return;
  if (type_ == TEXT_FUSE_NAME) {
    // An empty name is a valid answer ("fuse not in use"), as a fast packet only 4 bytes long
    parent_->stop_polling(vreg);
    publish_if_changed_(n2k_string(d, 4, d.size() - 4));
    return;
  }
  if (d.size() < 5) return;
  char buf[24];

  switch (type_) {
    case TEXT_DEVICE_STATE:
    case TEXT_BMS_STATE:
    case TEXT_DEVICE_MODE: {
      uint8_t state = d[4];
      if (state == 0xFF) return;  // not available
      const char *name = type_ == TEXT_DEVICE_STATE ? device_state_name(state)
                         : type_ == TEXT_BMS_STATE  ? lynx_bms_state_text(state)
                                                    : device_mode_text(state);
      if (name == nullptr) {
        snprintf(buf, sizeof(buf), "Unknown (%u)", (unsigned) state);
        name = buf;
      }
      publish_if_changed_(name);
      return;
    }
    case TEXT_FIRMWARE: {
      // un8 identifier (0 = the device itself) + un24 version
      if (d.size() < 8 || d[4] != 0) return;
      std::string v = format_firmware_version((uint32_t) d[5] | ((uint32_t) d[6] << 8) | ((uint32_t) d[7] << 16));
      if (v.empty()) return;
      parent_->stop_polling(vreg);
      publish_if_changed_(v);
      return;
    }
    case TEXT_SERIAL: {
      std::string s = n2k_string(d, 4, d.size() - 4);
      if (s.empty()) return;
      parent_->stop_polling(vreg);
      publish_if_changed_(s);
      return;
    }
    case TEXT_BMS_ERROR: {
      if (d[4] == 0xFF) return;  // not available
      publish_if_changed_(format_lynx_error(d[4]));
      return;
    }
    case TEXT_BMS_ALARMS:
      if (d.size() < 8) return;
      publish_if_changed_(format_hex32(le32(d, 4)));
      return;
    case TEXT_FUSE_NAME:
    case TEXT_ERROR_HISTORY:
      return;  // handled above
    case TEXT_PRODUCT_ID: {
      // un8 identifier + un16 product id + un8 flags
      if (d.size() < 7 || d[4] != 0) return;
      snprintf(buf, sizeof(buf), "0x%04X", (unsigned) le16(d, 5));
      parent_->stop_polling(vreg);
      publish_if_changed_(buf);
      return;
    }
  }
}

void VictronVecanVregText::dump_config() {
  LOG_TEXT_SENSOR("", "Victron VE.CAN Text", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X", register_id_());
  if (type_ == TEXT_ERROR_HISTORY)
    ESP_LOGCONFIG(TAG, "  Error %u of 4, time 0x%04X", (unsigned) index_, (unsigned) (VREG_BMS_ERROR_TIME_1 + index_ - 1));
}

}  // namespace victron_vecan
}  // namespace esphome
