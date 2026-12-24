#pragma once
#include "esphome/core/component.h"

#include <algorithm>
#include <utility>

namespace esphome {
namespace canbus {

enum Error : uint8_t { ERROR_OK = 0, ERROR_FAIL = 1 };

struct CanFrame {
  bool use_extended_id = false;
  bool remote_transmission_request = false;
  uint32_t can_id = 0;
  uint8_t can_data_length_code = 0;
  uint8_t data[8] = {};
  uint8_t payload_length() const { return std::min<uint8_t>(can_data_length_code, 8); }
};

struct Canbus {
  Error result = ERROR_OK;  // returned by send_data()
  int attempts = 0;
  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> tx;
  std::function<void(uint32_t, bool, bool, const std::vector<uint8_t> &)> cb;  // delivers a frame

  template<typename F> void add_callback(F callback) { cb = callback; }  // ESPHome < 2026.12
  template<typename F> void add_frame_callback(F callback) {
    cb = [callback](uint32_t can_id, bool extended_id, bool rtr, const std::vector<uint8_t> &d) {
      CanFrame frame;
      frame.can_id = can_id;
      frame.use_extended_id = extended_id;
      frame.remote_transmission_request = rtr;
      frame.can_data_length_code = d.size();
      std::copy_n(d.begin(), std::min<size_t>(d.size(), 8), frame.data);
      callback(frame);
    };
  }
  Error send_data(uint32_t can_id, bool, const std::vector<uint8_t> &data) {
    attempts++;
    if (result == ERROR_OK) tx.push_back({can_id, data});
    return result;
  }
};

}  // namespace canbus
}  // namespace esphome
