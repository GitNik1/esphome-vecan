#pragma once

// Pure VE.Can / NMEA2000 encoding and decoding helpers.
// No ESPHome dependencies: this header is also compiled by the host tests
// in tests/test_codec.cpp.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace esphome {
namespace victron_vecan {

// ---------------------------------------------------------------------------
// Little-endian helpers (callers check the size)
// ---------------------------------------------------------------------------

inline uint16_t le16(const std::vector<uint8_t> &d, size_t offset) {
  return (uint16_t) d[offset] | ((uint16_t) d[offset + 1] << 8);
}

inline int16_t le16s(const std::vector<uint8_t> &d, size_t offset) { return (int16_t) le16(d, offset); }

inline uint32_t le32(const std::vector<uint8_t> &d, size_t offset) {
  return (uint32_t) d[offset] | ((uint32_t) d[offset + 1] << 8) | ((uint32_t) d[offset + 2] << 16) |
         ((uint32_t) d[offset + 3] << 24);
}

// ---------------------------------------------------------------------------
// 29-bit CAN IDs (J1939 / NMEA2000)
// ---------------------------------------------------------------------------

inline uint32_t pgn_from_can_id(uint32_t can_id) {
  uint32_t pf = (can_id >> 16) & 0xFF;
  if (pf < 240) return (can_id >> 8) & 0x1FF00;  // PDU1: PS is the destination
  return (can_id >> 8) & 0x1FFFF;                 // PDU2: PS is part of the PGN
}

inline uint8_t src_from_can_id(uint32_t can_id) { return can_id & 0xFF; }

// Destination address of a PDU1 frame, 0xFF (global) for PDU2 frames.
inline uint8_t dest_from_can_id(uint32_t can_id) {
  uint32_t pf = (can_id >> 16) & 0xFF;
  return pf < 240 ? (uint8_t) ((can_id >> 8) & 0xFF) : 0xFF;
}

inline uint32_t make_can_id(uint8_t priority, uint32_t pgn, uint8_t dest, uint8_t src) {
  uint32_t pf = (pgn >> 8) & 0xFF;
  uint32_t id = ((uint32_t) (priority & 0x07) << 26) | ((pgn & 0x1FF00) << 8) | src;
  if (pf < 240) {
    id |= (uint32_t) dest << 8;
  } else {
    id |= (pgn & 0xFF) << 8;
  }
  return id;
}

// ---------------------------------------------------------------------------
// VREG frames (VE.Can-registers-public.pdf): 0x66 0x99 regId.L regId.H data...
// ---------------------------------------------------------------------------

static const uint8_t VREG_MFR_LOW = 0x66;
static const uint8_t VREG_MFR_HIGH = 0x99;
static const uint16_t VREG_CMD_REQUEST = 0x0001;
static const uint16_t VREG_CMD_ACK = 0x0002;
static const uint16_t VREG_ERR_NOT_SUPPORTED = 0x8000;

enum VregDataType : uint8_t {
  VREG_UN8 = 0,
  VREG_UN16,
  VREG_SN16,
  VREG_UN32,
  VREG_SN32,
};

inline uint8_t vreg_type_size(VregDataType type) {
  switch (type) {
    case VREG_UN8: return 1;
    case VREG_UN16:
    case VREG_SN16: return 2;
    default: return 4;
  }
}

// Decodes a value at data byte `offset` (0 = frame byte 4). Returns NAN for the
// type's "not available" marker or when the frame is too short.
inline float decode_vreg_value(const std::vector<uint8_t> &d, VregDataType type, size_t offset = 0) {
  size_t pos = 4 + offset;
  if (d.size() < pos + vreg_type_size(type)) return NAN;
  switch (type) {
    case VREG_UN8:
      return d[pos] == 0xFF ? NAN : (float) d[pos];
    case VREG_UN16: {
      uint16_t v = le16(d, pos);
      return v == 0xFFFF ? NAN : (float) v;
    }
    case VREG_SN16: {
      uint16_t v = le16(d, pos);
      return v == 0x7FFF ? NAN : (float) (int16_t) v;
    }
    case VREG_UN32: {
      uint32_t v = le32(d, pos);
      return v == 0xFFFFFFFFUL ? NAN : (float) v;
    }
    case VREG_SN32: {
      uint32_t v = le32(d, pos);
      return v == 0x7FFFFFFFUL ? NAN : (float) (int32_t) v;
    }
  }
  return NAN;
}

// Request one register (mask 0xFFFF = exactly this register).
inline std::vector<uint8_t> vreg_request_frame(uint16_t reg) {
  return {VREG_MFR_LOW, VREG_MFR_HIGH, (uint8_t) (VREG_CMD_REQUEST & 0xFF), (uint8_t) (VREG_CMD_REQUEST >> 8),
          (uint8_t) (reg & 0xFF), (uint8_t) (reg >> 8), 0xFF, 0xFF};
}

// Write a register; unused bytes are padded with 0x00.
inline std::vector<uint8_t> vreg_write_frame(uint16_t reg, uint32_t value, uint8_t len) {
  std::vector<uint8_t> f = {VREG_MFR_LOW, VREG_MFR_HIGH, (uint8_t) (reg & 0xFF), (uint8_t) (reg >> 8), 0, 0, 0, 0};
  for (uint8_t i = 0; i < len && i < 4; i++) f[4 + i] = (uint8_t) (value >> (8 * i));
  return f;
}

// Write a string register the way a GX does it (docs/VREG.md "Remaining settings"): up to 4
// characters as a single VREG frame padded with 0x00, longer ones as the payload of a VREG fast
// packet (PGN 126720): 66 99 <reg> + ASCII, no terminator. Strings longer than 32 are cut.
static const size_t VREG_STRING_MAX = 32;
inline bool vreg_string_fits_single_frame(const std::string &s) { return s.size() <= 4; }
inline std::vector<uint8_t> vreg_string_single_frame(uint16_t reg, const std::string &s) {
  std::vector<uint8_t> f = {VREG_MFR_LOW, VREG_MFR_HIGH, (uint8_t) (reg & 0xFF), (uint8_t) (reg >> 8), 0, 0, 0, 0};
  for (size_t i = 0; i < s.size() && i < 4; i++) f[4 + i] = (uint8_t) s[i];
  return f;
}
inline std::vector<uint8_t> vreg_string_payload(uint16_t reg, const std::string &s) {
  std::vector<uint8_t> p = {VREG_MFR_LOW, VREG_MFR_HIGH, (uint8_t) (reg & 0xFF), (uint8_t) (reg >> 8)};
  for (size_t i = 0; i < s.size() && i < VREG_STRING_MAX; i++) p.push_back((uint8_t) s[i]);
  return p;
}

// A VREG message is at least manufacturer code + register (4 bytes). The value behind it can be
// empty or a single byte: a fast packet with a short string is only 4 or 5 bytes long.
inline bool vreg_has_header(const std::vector<uint8_t> &d) {
  return d.size() >= 4 && d[0] == VREG_MFR_LOW && d[1] == VREG_MFR_HIGH;
}

// Meaning of a VACK code (regId 0x0002, bytes 6-7). The high byte carries the
// meaning, the low byte optional extra information.
inline const char *vack_code_text(uint16_t code) {
  uint8_t hi = code >> 8;
  if (code == 0x8500) return "broadcast NACK: device could not send a NACK (out of resources)";
  if (hi <= 0x3F) return hi == 0 ? "ACK" : "common ACK";
  if (hi <= 0x7F) return "register specific ACK";
  switch (hi) {
    case 0x80: return "VREG not supported";
    case 0x81: return "request not supported";
    case 0x82: return "command not supported";
    case 0x83: return "invalid value / not allowed";
    case 0x86: return "VE.Bus: another panel controls the system";
    default: break;
  }
  if (hi <= 0xBF) return "error";
  return "register specific error";
}

// Short description of a VREG frame for the frame dump (dump_frames), "" if the
// data is not a Victron VREG: "VREQ 0x2107/0xFFFF", "VACK 0x0370 0x8001",
// "VREG 0x0FFF: 8C 19 00 00".
inline std::string vreg_frame_text(const std::vector<uint8_t> &d) {
  if (d.size() < 4 || d[0] != VREG_MFR_LOW || d[1] != VREG_MFR_HIGH) return "";
  const uint16_t reg = le16(d, 2);
  char buf[96];
  if (reg == VREG_CMD_REQUEST && d.size() >= 8) {
    std::snprintf(buf, sizeof(buf), "VREQ 0x%04X/0x%04X", (unsigned) le16(d, 4), (unsigned) le16(d, 6));
    return buf;
  }
  if (reg == VREG_CMD_ACK && d.size() >= 8) {
    std::snprintf(buf, sizeof(buf), "VACK 0x%04X 0x%04X", (unsigned) le16(d, 4), (unsigned) le16(d, 6));
    return buf;
  }
  std::string s;
  std::snprintf(buf, sizeof(buf), "VREG 0x%04X:", (unsigned) reg);
  s = buf;
  for (size_t i = 4; i < d.size(); i++) {
    std::snprintf(buf, sizeof(buf), " %02X", (unsigned) d[i]);
    s += buf;
  }
  return s;
}

// Lynx BMS state (VREG 0x2102, un8). Same numbering as the documented Lynx Ion state
// 0x0371: a Lynx Smart BMS reports 9 while a GX shows "Running" (capture 2026-12-15).
inline const char *lynx_bms_state_text(uint8_t state) {
  if (state <= 8) return "Initializing";
  switch (state) {
    case 9: return "Running";
    case 10: return "Error";
    case 11: return "Standby";
    case 12: return "Shutting Down";
    default: return nullptr;
  }
}

// Device mode (VREG 0x0200, un8, VE.Can-registers-public.pdf). A Lynx Smart BMS reports
// 3 while a GX shows its switch as "On".
inline const char *device_mode_text(uint8_t mode) {
  switch (mode) {
    case 1: return "Charger Only";
    case 2: return "Inverter Only";
    case 3: return "On";
    case 4: return "Off";
    case 5: return "Eco";
    default: return nullptr;
  }
}

// Lynx BMS error code (VREG 0x2101, un8). A GX shows these errors as "#25 Pre-Charge
// error" / "#26 Safety contactor error": the numbers are the bit positions of the
// documented Lynx Ion error flags (0x0372), so that list is used as the text table.
// Returns nullptr for codes without a known text.
inline const char *lynx_error_text(uint8_t code) {
  switch (code) {
    case 0: return "No error";
    case 1: return "Battery initialization error";
    case 2: return "No batteries connected";
    case 3: return "Unknown battery";
    case 4: return "Different battery types connected";
    case 5: return "Incorrect number of batteries";
    case 6: return "Lynx Shunt not found";
    case 7: return "Battery measure error";
    case 8: return "Internal calculation error";
    case 9: return "Incorrect number of batteries in series";
    case 10: return "Incorrect number of batteries in parallel";
    case 11: return "Hardware error";
    case 12: return "Watchdog error";
    case 13: return "Over-voltage error";
    case 14: return "Under-voltage error";
    case 15: return "Over-temperature error";
    case 16: return "Under-temperature error";
    case 22: return "ADC timeout";
    case 23: return "Slave error";
    case 24: return "Slave warning";
    case 25: return "Pre-charge error";
    case 26: return "Safety contactor error";
    case 27: return "Over-current on external output";
    default: return nullptr;
  }
}

// "#25 Pre-charge error" like a GX shows it, "#30" for codes without a text.
inline std::string format_lynx_error(uint8_t code) {
  char buf[48];
  const char *text = lynx_error_text(code);
  if (text != nullptr) {
    std::snprintf(buf, sizeof(buf), "#%u %s", (unsigned) code, text);
  } else {
    std::snprintf(buf, sizeof(buf), "#%u", (unsigned) code);
  }
  return buf;
}

// Firmware version (VREG 0x0102, un24 BCD, data bytes 1-3 after the identifier).
// 2-byte form 0x00MMmm -> "v2.01" (major may carry an RC letter: 0x00C201 -> "vC2.01");
// 3-byte form 0xMMmmbb -> "v3.02" for bb = 0xFF (release), else "v3.02-beta-01".
// Returns "" for 0xFFFFFF (no firmware).
inline std::string format_firmware_version(uint32_t v) {
  v &= 0xFFFFFF;
  if (v == 0xFFFFFF) return "";
  char buf[24];
  if ((v >> 16) == 0) {
    std::snprintf(buf, sizeof(buf), "v%X.%02X", (unsigned) ((v >> 8) & 0xFF), (unsigned) (v & 0xFF));
  } else if ((v & 0xFF) == 0xFF) {
    std::snprintf(buf, sizeof(buf), "v%X.%02X", (unsigned) (v >> 16), (unsigned) ((v >> 8) & 0xFF));
  } else {
    std::snprintf(buf, sizeof(buf), "v%X.%02X-beta-%02X", (unsigned) (v >> 16), (unsigned) ((v >> 8) & 0xFF),
                  (unsigned) (v & 0xFF));
  }
  return buf;
}

// VACK/NACK frame (regId 0x0002): register + code, sent to the originator.
inline std::vector<uint8_t> vreg_ack_frame(uint16_t reg, uint16_t code) {
  return {VREG_MFR_LOW, VREG_MFR_HIGH, (uint8_t) (VREG_CMD_ACK & 0xFF), (uint8_t) (VREG_CMD_ACK >> 8),
          (uint8_t) (reg & 0xFF), (uint8_t) (reg >> 8), (uint8_t) (code & 0xFF), (uint8_t) (code >> 8)};
}

// The register a VREG frame addressed to us asks for or wants to change, so it can be
// answered with a NACK. Returns false for frames that need no answer (not a VREG, or
// itself a VACK). A request (0x0001) names the register in bytes 4-5, a command
// (write) is the register itself.
inline bool vreg_needs_nack(const std::vector<uint8_t> &d, uint16_t &reg) {
  if (d.size() < 4 || d[0] != VREG_MFR_LOW || d[1] != VREG_MFR_HIGH) return false;
  const uint16_t id = le16(d, 2);
  if (id == VREG_CMD_ACK || id == 0x0000) return false;
  if (id == VREG_CMD_REQUEST) {
    if (d.size() < 6) return false;
    reg = le16(d, 4);
    return true;
  }
  reg = id;
  return true;
}

// Remembers when each VREG was last received. Devices broadcast many registers
// on change (the Lynx Smart BMS sends SoC about once per second), so a register
// received within the current poll window does not need to be requested.
class VregRxTracker {
 public:
  void record(uint16_t reg, uint32_t now_ms) { last_rx_[reg] = now_ms; }

  // true if `reg` was received less than `window_ms` before `now_ms`
  // (millis() wrap-around safe through unsigned subtraction)
  bool is_fresh(uint16_t reg, uint32_t now_ms, uint32_t window_ms) const {
    auto it = last_rx_.find(reg);
    if (it == last_rx_.end()) return false;
    return (uint32_t) (now_ms - it->second) < window_ms;
  }

  // true if `reg` was received at or after `since_ms` (both relative to `now_ms`)
  bool received_since(uint16_t reg, uint32_t since_ms, uint32_t now_ms) const {
    auto it = last_rx_.find(reg);
    if (it == last_rx_.end()) return false;
    return (uint32_t) (now_ms - it->second) <= (uint32_t) (now_ms - since_ms);
  }

  // Registers received before, but not for at least `timeout_ms`. They are forgotten here, so
  // each one is reported once until it is received again.
  std::vector<uint16_t> take_expired(uint32_t now_ms, uint32_t timeout_ms) {
    std::vector<uint16_t> expired;
    for (auto it = last_rx_.begin(); it != last_rx_.end();) {
      if ((uint32_t) (now_ms - it->second) >= timeout_ms) {
        expired.push_back(it->first);
        it = last_rx_.erase(it);
      } else {
        ++it;
      }
    }
    return expired;
  }

  void clear() { last_rx_.clear(); }

 protected:
  std::map<uint16_t, uint32_t> last_rx_;
};

// ---------------------------------------------------------------------------
// Group requests: VREQ (0x0001) carries a register id and a mask, and the device
// answers every register whose id AND mask equals the requested id. A mask of
// 0xFFE0 with id 0x0300 asks for 0x0300..0x031F in one frame.
// ---------------------------------------------------------------------------

struct VregGroupPlan {
  uint16_t base{0};
  uint16_t mask{0xFFFF};  // 0xFFFF = single register
  std::vector<uint16_t> members;
};

// Request frame with a mask (0xFFFF = exactly this register).
inline std::vector<uint8_t> vreg_request_frame(uint16_t reg, uint16_t mask) {
  return {VREG_MFR_LOW, VREG_MFR_HIGH, (uint8_t) (VREG_CMD_REQUEST & 0xFF), (uint8_t) (VREG_CMD_REQUEST >> 8),
          (uint8_t) (reg & 0xFF), (uint8_t) (reg >> 8), (uint8_t) (mask & 0xFF), (uint8_t) (mask >> 8)};
}

// Groups registers into aligned blocks of 2^k registers (k <= max_bits). A block is
// used when it holds at least two wanted registers and they fill at least a quarter
// of it, so the device does not answer many registers nobody asked for. Everything
// else stays a single request.
inline std::vector<VregGroupPlan> plan_vreg_groups(std::vector<uint16_t> regs, uint8_t max_bits = 5) {
  std::sort(regs.begin(), regs.end());
  regs.erase(std::unique(regs.begin(), regs.end()), regs.end());
  std::vector<bool> used(regs.size(), false);
  std::vector<VregGroupPlan> plan;
  for (size_t i = 0; i < regs.size(); i++) {
    if (used[i]) continue;
    VregGroupPlan group;
    group.base = regs[i];
    group.members = {regs[i]};
    for (int k = max_bits; k >= 1; k--) {
      uint32_t size = 1UL << k;
      uint16_t base = regs[i] & (uint16_t) ~(size - 1);
      std::vector<uint16_t> members;
      for (size_t j = i; j < regs.size() && regs[j] < base + size; j++) {
        if (!used[j]) members.push_back(regs[j]);
      }
      if (members.size() >= 2 && members.size() * 4 >= size) {
        group.base = base;
        group.mask = (uint16_t) ~(size - 1);
        group.members = members;
        break;
      }
    }
    for (size_t j = i; j < regs.size(); j++) {
      if (std::find(group.members.begin(), group.members.end(), regs[j]) != group.members.end()) used[j] = true;
    }
    plan.push_back(group);
  }
  return plan;
}

// ---------------------------------------------------------------------------
// ISO 11783 request (PGN 59904): requested PGN, 3 bytes little endian
// ---------------------------------------------------------------------------

inline std::vector<uint8_t> iso_request_frame(uint32_t pgn) {
  return {(uint8_t) (pgn & 0xFF), (uint8_t) ((pgn >> 8) & 0xFF), (uint8_t) ((pgn >> 16) & 0xFF)};
}

inline uint32_t iso_requested_pgn(const std::vector<uint8_t> &d) {
  if (d.size() < 3) return 0;
  return (uint32_t) d[0] | ((uint32_t) d[1] << 8) | ((uint32_t) d[2] << 16);
}

// ---------------------------------------------------------------------------
// ISO NAME (PGN 60928, 8 bytes little endian). The lower NAME wins a conflict.
// ---------------------------------------------------------------------------

struct IsoName {
  uint32_t identity{0};       // 21 bits
  uint16_t manufacturer{0};   // 11 bits
  uint8_t ecu_instance{0};    // 3 bits
  uint8_t function_instance{0};  // 5 bits
  uint8_t function{0};        // 8 bits
  uint8_t device_class{0};    // 7 bits
  uint8_t system_instance{0};  // 4 bits
  uint8_t industry_group{0};  // 3 bits
  bool arbitrary_address{true};
};

inline uint64_t encode_iso_name(const IsoName &n) {
  return ((uint64_t) (n.identity & 0x1FFFFF)) | ((uint64_t) (n.manufacturer & 0x7FF) << 21) |
         ((uint64_t) (n.ecu_instance & 0x07) << 32) | ((uint64_t) (n.function_instance & 0x1F) << 35) |
         ((uint64_t) n.function << 40) | ((uint64_t) (n.device_class & 0x7F) << 49) |
         ((uint64_t) (n.system_instance & 0x0F) << 56) | ((uint64_t) (n.industry_group & 0x07) << 60) |
         ((uint64_t) (n.arbitrary_address ? 1 : 0) << 63);
}

inline std::vector<uint8_t> iso_name_frame(uint64_t name) {
  std::vector<uint8_t> f(8);
  for (int i = 0; i < 8; i++) f[i] = (uint8_t) (name >> (8 * i));
  return f;
}

inline uint64_t iso_name_from_frame(const std::vector<uint8_t> &d) {
  uint64_t name = 0;
  for (size_t i = 0; i < 8 && i < d.size(); i++) name |= (uint64_t) d[i] << (8 * i);
  return name;
}

// Bit field test for binary sensors: the field of `width` bits starting at `bit` equals on_value;
// with any_field every field of that width from `bit` up to bit 31 is checked.
inline bool field_match(uint32_t value, uint8_t bit, uint8_t width, uint8_t on_value, bool any_field) {
  const uint32_t mask = width >= 32 ? 0xFFFFFFFFu : ((1u << width) - 1);
  for (uint32_t b = bit; b + width <= 32; b += width) {
    if (((value >> b) & mask) == on_value) return true;
    if (!any_field) return false;
  }
  return false;
}

// Read-modify-write of a bit field setting: value with the bits of mask set or cleared.
inline uint32_t set_bits(uint32_t value, uint32_t mask, bool on) { return on ? (value | mask) : (value & ~mask); }

// Raw un32 bit field as text, e.g. "0x05551555". A sensor state is a float (24 bit mantissa) and
// would round the lowest bits away.
inline std::string format_hex32(uint32_t value) {
  char buf[11];
  std::snprintf(buf, sizeof(buf), "0x%08X", (unsigned) value);
  return buf;
}

// Age of an event as text: "45 s", "12 min", "5 h 3 min", "263 d 16 h".
inline std::string format_age(uint32_t seconds) {
  char buf[32];
  if (seconds < 60) {
    std::snprintf(buf, sizeof(buf), "%u s", (unsigned) seconds);
  } else if (seconds < 3600) {
    std::snprintf(buf, sizeof(buf), "%u min", (unsigned) (seconds / 60));
  } else if (seconds < 86400) {
    std::snprintf(buf, sizeof(buf), "%u h %u min", (unsigned) (seconds / 3600), (unsigned) (seconds % 3600 / 60));
  } else {
    std::snprintf(buf, sizeof(buf), "%u d %u h", (unsigned) (seconds / 86400), (unsigned) (seconds % 86400 / 3600));
  }
  return buf;
}

// One entry of the Lynx error history (0x2110 code, 0x2115-0x2118 time): "#25 Pre-charge
// error, 263 d 16 h ago". The time stamp is the BMS uptime when the error happened, so the
// age needs the current uptime (0x0120); without a usable time (0xFFFFFFFF, unknown uptime,
// or a time stamp after the current uptime = the BMS restarted since) the age is left out.
static const uint32_t ERROR_TIME_NONE = 0xFFFFFFFF;
inline std::string format_lynx_error_history(uint8_t code, uint32_t error_uptime, uint32_t uptime) {
  std::string s = format_lynx_error(code);
  if (code == 0 || error_uptime == ERROR_TIME_NONE || uptime == ERROR_TIME_NONE || error_uptime > uptime)
    return s;
  return s + ", " + format_age(uptime - error_uptime) + " ago";
}

// ---------------------------------------------------------------------------
// NMEA2000 strings
// ---------------------------------------------------------------------------

// Fixed-length ASCII field padded with 0x00, 0xFF, '@' or spaces.
inline std::string n2k_string(const std::vector<uint8_t> &d, size_t offset, size_t len) {
  if (d.size() < offset + len) return "";
  std::string s(d.begin() + offset, d.begin() + offset + len);
  size_t nul = s.find('\0');
  if (nul != std::string::npos) s.resize(nul);
  size_t end = s.find_last_not_of(std::string("\xFF@ ", 3));
  return end == std::string::npos ? "" : s.substr(0, end + 1);
}

// ---------------------------------------------------------------------------
// PGN decoders (canboat field order)
// ---------------------------------------------------------------------------

// PGN 127508 Battery Status (single frame): instance, voltage 0.01 V,
// current 0.1 A signed, temperature 0.01 K, SID. NAN = not available.
struct BatteryStatus {
  float voltage{NAN};
  float current{NAN};
  float temperature_c{NAN};
};

inline bool decode_battery_status(const std::vector<uint8_t> &d, BatteryStatus &out) {
  if (d.size() < 7) return false;
  uint16_t v = le16(d, 1);
  int16_t i = le16s(d, 3);
  uint16_t t = le16(d, 5);
  out.voltage = v == 0xFFFF || v == 0x7FFF ? NAN : (int16_t) v * 0.01f;
  out.current = i == 0x7FFF ? NAN : i * 0.1f;
  out.temperature_c = t == 0xFFFF ? NAN : t * 0.01f - 273.15f;
  return true;
}

// PGN 127506 DC Detailed Status (fast packet, 11 bytes): SID, instance, DC type,
// SoC % (byte 3), SoH % (byte 4), time remaining 60 s (bytes 5-6), ...
struct DcDetailedStatus {
  float soc{NAN};
  float time_remaining_min{NAN};
};

inline bool decode_dc_detailed_status(const std::vector<uint8_t> &d, DcDetailedStatus &out) {
  if (d.size() < 7) return false;
  out.soc = d[3] <= 100 ? (float) d[3] : NAN;
  uint16_t t = le16(d, 5);
  out.time_remaining_min = t < 0xFFFD ? (float) t : NAN;
  return true;
}

// PGN 127501 Switch Bank Status: instance, then 2 bits per switch (1 = on).
struct SwitchBank {
  bool contactor{false};
  bool alarm{false};
  bool low_voltage{false};
  bool high_voltage{false};
};

inline bool decode_switch_bank(const std::vector<uint8_t> &d, SwitchBank &out) {
  if (d.size() < 2) return false;
  auto on = [&](int shift) { return ((d[1] >> shift) & 0x03) == 1; };
  out.contactor = on(0);
  out.alarm = on(2);
  out.low_voltage = on(4);
  out.high_voltage = on(6);
  return true;
}

// ---------------------------------------------------------------------------
// PGN 126996 Product Information (fast packet, 134 bytes, canboat field order):
// 0-1 NMEA 2000 version (0.001), 2-3 product code, 4-35 model ID, 36-67 software
// version, 68-99 model version, 100-131 model serial code, 132 certification
// level, 133 load equivalency (x 50 mA). Strings are padded with 0xFF.
// ---------------------------------------------------------------------------

static const size_t PRODUCT_INFO_LEN = 134;

inline void put_n2k_string(std::vector<uint8_t> &d, size_t offset, const std::string &s, size_t len) {
  for (size_t i = 0; i < len; i++) d[offset + i] = i < s.size() ? (uint8_t) s[i] : 0xFF;
}

inline std::vector<uint8_t> product_info_payload(uint16_t n2k_version, uint16_t product_code,
                                                 const std::string &model_id, const std::string &software,
                                                 const std::string &model_version, const std::string &serial,
                                                 uint8_t certification_level, uint8_t load_equivalency) {
  std::vector<uint8_t> d(PRODUCT_INFO_LEN, 0xFF);
  d[0] = n2k_version & 0xFF;
  d[1] = n2k_version >> 8;
  d[2] = product_code & 0xFF;
  d[3] = product_code >> 8;
  put_n2k_string(d, 4, model_id, 32);
  put_n2k_string(d, 36, software, 32);
  put_n2k_string(d, 68, model_version, 32);
  put_n2k_string(d, 100, serial, 32);
  d[132] = certification_level;
  d[133] = load_equivalency;
  return d;
}

// Splits a payload (at most 223 bytes) into NMEA2000 fast-packet frames for
// sequence id `seq` (0-7); the last frame is padded with 0xFF.
inline std::vector<std::vector<uint8_t>> fast_packet_frames(const std::vector<uint8_t> &payload, uint8_t seq) {
  std::vector<std::vector<uint8_t>> frames;
  const uint8_t s = (uint8_t) ((seq & 0x07) << 5);
  std::vector<uint8_t> f(8, 0xFF);
  f[0] = s;
  f[1] = (uint8_t) payload.size();
  size_t pos = 0;
  for (size_t i = 2; i < 8 && pos < payload.size(); i++) f[i] = payload[pos++];
  frames.push_back(f);
  uint8_t counter = 1;
  while (pos < payload.size()) {
    std::vector<uint8_t> c(8, 0xFF);
    c[0] = (uint8_t) (s | (counter++ & 0x1F));
    for (size_t i = 1; i < 8 && pos < payload.size(); i++) c[i] = payload[pos++];
    frames.push_back(c);
  }
  return frames;
}

// ---------------------------------------------------------------------------
// NMEA2000 fast-packet reassembly
// Frame 0: byte 0 = sequence (bits 5-7) | counter 0, byte 1 = total length,
//          bytes 2-7 = first 6 payload bytes
// Frame N: byte 0 = sequence | counter N, bytes 1-7 = next 7 payload bytes
// ---------------------------------------------------------------------------

class FastPacketAssembler {
 public:
  // key identifies the sender (e.g. pgn << 8 | source); the sequence id in the
  // frame separates packets one sender sends interleaved (a Lynx Smart BMS answers
  // a masked request with several fast packets at once). Returns true and fills
  // `out` when a message is complete.
  bool add(uint32_t key, const std::vector<uint8_t> &frame, std::vector<uint8_t> &out) {
    if (frame.size() < 2) return false;
    uint8_t counter = frame[0] & 0x1F;
    uint8_t seq = (frame[0] >> 5) & 0x07;
    const uint64_t stream = ((uint64_t) key << 3) | seq;
    Packet &p = packets_[stream];

    if (counter == 0) {
      uint8_t total = frame[1];
      p.data.assign(total, 0xFF);
      size_t n = frame.size() - 2;
      if (n > 6) n = 6;
      if (n > total) n = total;
      std::copy(frame.begin() + 2, frame.begin() + 2 + n, p.data.begin());
      p.received = 1;
      p.next = 1;
      p.total_frames = total <= 6 ? 1 : (uint8_t) (1 + (total - 6 + 6) / 7);
      if (p.received >= p.total_frames) return finish_(stream, out);
      return false;
    }

    // Continuation without a matching start, or out of order: drop the packet
    if (p.data.empty() || counter != p.next) {
      p.data.clear();
      return false;
    }
    size_t offset = 6 + (size_t) (counter - 1) * 7;
    if (offset >= p.data.size()) {
      p.data.clear();
      return false;
    }
    size_t n = frame.size() - 1;
    if (n > 7) n = 7;
    if (n > p.data.size() - offset) n = p.data.size() - offset;
    std::copy(frame.begin() + 1, frame.begin() + 1 + n, p.data.begin() + offset);
    p.received++;
    p.next++;
    if (p.received >= p.total_frames) return finish_(stream, out);
    return false;
  }

  void clear() { packets_.clear(); }

 protected:
  struct Packet {
    uint8_t received{0};
    uint8_t next{0};
    uint8_t total_frames{0};
    std::vector<uint8_t> data;
  };

  bool finish_(uint64_t stream, std::vector<uint8_t> &out) {
    out = packets_[stream].data;
    packets_.erase(stream);
    return true;
  }

  std::map<uint64_t, Packet> packets_;
};

}  // namespace victron_vecan
}  // namespace esphome
