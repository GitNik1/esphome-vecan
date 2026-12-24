#pragma once
#include "esphome/core/component.h"
namespace esphome{namespace switch_{struct Switch:Ent{bool state=false;void publish_state(bool s){state=s;hs=true;}virtual void write_state(bool)=0;void set(bool b){write_state(b);}};}}
