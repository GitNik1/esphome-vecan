#pragma once

// Pure VE.Can / NMEA2000 encoding and decoding helpers.
// No ESPHome dependencies: this header is also compiled by the host tests
// in tests/test_codec.cpp.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

  void clear() { last_rx_.clear(); }

 protected:
  std::map<uint16_t, uint32_t> last_rx_;
};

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
// NMEA2000 fast-packet reassembly
// Frame 0: byte 0 = sequence (bits 5-7) | counter 0, byte 1 = total length,
//          bytes 2-7 = first 6 payload bytes
// Frame N: byte 0 = sequence | counter N, bytes 1-7 = next 7 payload bytes
// ---------------------------------------------------------------------------

class FastPacketAssembler {
 public:
  // key identifies the stream (e.g. pgn << 8 | source). Returns true and fills
  // `out` when the message is complete.
  bool add(uint32_t key, const std::vector<uint8_t> &frame, std::vector<uint8_t> &out) {
    if (frame.size() < 2) return false;
    uint8_t counter = frame[0] & 0x1F;
    uint8_t seq = (frame[0] >> 5) & 0x07;
    Packet &p = packets_[key];

    if (counter == 0) {
      uint8_t total = frame[1];
      p.seq = seq;
      p.data.assign(total, 0xFF);
      size_t n = frame.size() - 2;
      if (n > 6) n = 6;
      if (n > total) n = total;
      std::copy(frame.begin() + 2, frame.begin() + 2 + n, p.data.begin());
      p.received = 1;
      p.next = 1;
      p.total_frames = total <= 6 ? 1 : (uint8_t) (1 + (total - 6 + 6) / 7);
      if (p.received >= p.total_frames) return finish_(key, out);
      return false;
    }

    // Continuation without a matching start, or out of order: drop the packet
    if (p.data.empty() || p.seq != seq || counter != p.next) {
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
    if (p.received >= p.total_frames) return finish_(key, out);
    return false;
  }

  void clear() { packets_.clear(); }

 protected:
  struct Packet {
    uint8_t seq{0xFF};
    uint8_t received{0};
    uint8_t next{0};
    uint8_t total_frames{0};
    std::vector<uint8_t> data;
  };

  bool finish_(uint32_t key, std::vector<uint8_t> &out) {
    out = packets_[key].data;
    packets_.erase(key);
    return true;
  }

  std::map<uint32_t, Packet> packets_;
};

}  // namespace victron_vecan
}  // namespace esphome
