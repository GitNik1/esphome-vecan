#pragma once
#include "esphome/core/component.h"
namespace esphome{namespace binary_sensor{struct BinarySensor:Ent{bool state=false;void publish_state(bool s){state=s;hs=true;}void invalidate_state(){hs=false;}};}}
