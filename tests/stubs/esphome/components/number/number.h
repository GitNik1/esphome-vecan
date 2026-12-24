#pragma once
#include "esphome/core/component.h"
namespace esphome {
namespace number {
struct Number : Ent {
  float state = NAN;
  void publish_state(float s) { state = s; hs = true; }
  virtual void control(float) = 0;
  void set(float value) { control(value); }
};
}  // namespace number
}  // namespace esphome
