#pragma once
#include "esphome/core/component.h"
namespace esphome{namespace sensor{struct Sensor:Ent{float state=NAN;void publish_state(float s){state=s;hs=true;}};}}
