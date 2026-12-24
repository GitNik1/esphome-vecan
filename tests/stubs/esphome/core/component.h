#pragma once
// Minimal ESPHome stand-ins for tests/test_hub.cpp (host build without ESPHome).
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace esphome {

extern uint32_t test_millis;
inline uint32_t millis() { return test_millis; }

namespace setup_priority {
static const float DATA = 600;
}

struct Component {
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void loop() {}
  virtual void dump_config() {}
  virtual float get_setup_priority() const { return 0; }
};

struct PollingComponent : Component {
  explicit PollingComponent(uint32_t interval) : interval_(interval) {}
  virtual void update() {}
  void set_update_interval(uint32_t interval) { interval_ = interval; }
  uint32_t get_update_interval() const { return interval_; }
  uint32_t interval_;
};

struct Ent {
  bool hs = false;
  bool has_state() const { return hs; }
};

}  // namespace esphome
