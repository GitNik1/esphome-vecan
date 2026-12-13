#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace esphome {
namespace victron_vecan {

// Data types of VREG values (VE.Can-registers-public.pdf). The value starts at
// byte 4 of the frame, little endian.
enum VregDataType : uint8_t {
  VREG_UN8 = 0,
  VREG_UN16,
  VREG_SN16,
  VREG_UN32,
  VREG_SN32,
};

// Decodes a VREG value; returns NAN for the type's "not available" marker.
inline float decode_vreg_value(const std::vector<uint8_t> &d, VregDataType type) {
  if (d.size() < 8) return NAN;
  uint32_t u32 = (uint32_t) d[4] | ((uint32_t) d[5] << 8) | ((uint32_t) d[6] << 16) | ((uint32_t) d[7] << 24);
  uint16_t u16 = (uint16_t) (u32 & 0xFFFF);
  switch (type) {
    case VREG_UN8:
      return d[4] == 0xFF ? NAN : (float) d[4];
    case VREG_UN16:
      return u16 == 0xFFFF ? NAN : (float) u16;
    case VREG_SN16:
      return u16 == 0x7FFF ? NAN : (float) (int16_t) u16;
    case VREG_UN32:
      return u32 == 0xFFFFFFFFUL ? NAN : (float) u32;
    case VREG_SN32:
      return u32 == 0x7FFFFFFFUL ? NAN : (float) (int32_t) u32;
  }
  return NAN;
}

}  // namespace victron_vecan
}  // namespace esphome
