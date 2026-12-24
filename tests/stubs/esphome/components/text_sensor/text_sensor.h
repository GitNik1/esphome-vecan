#pragma once
#include "esphome/core/component.h"
namespace esphome{namespace text_sensor{struct TextSensor:Ent{std::string state;void publish_state(const std::string&s){state=s;hs=true;}};}}
