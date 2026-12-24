#pragma once
#include <cstdint>
#include <cstring>
namespace esphome{inline void get_mac_address_raw(uint8_t*m){memset(m,7,6);}}
