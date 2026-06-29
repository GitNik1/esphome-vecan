#include "victron_vecan.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan";

// Helper: little-endian uint16 from byte array
static uint16_t le16(const std::vector<uint8_t> &d, size_t offset) {
  return (uint16_t) d[offset] | ((uint16_t) d[offset + 1] << 8);
}

// Helper: little-endian int16
static int16_t le16s(const std::vector<uint8_t> &d, size_t offset) {
  return (int16_t) le16(d, offset);
}

void VictronVecan::setup() {
  canbus_->add_trigger(new canbus::CanbusTrigger(
      [this](uint32_t can_id, bool rtr, std::vector<uint8_t> data) {
        this->on_frame(can_id, rtr, data);
      },
      0x00000000, 0x00000000, true  // receive all extended frames
  ));
  ESP_LOGCONFIG(TAG, "VictronVecan setup complete");
}

void VictronVecan::dump_config() {
  ESP_LOGCONFIG(TAG, "Victron VE.CAN:");
  LOG_SENSOR("  ", "Voltage", voltage_);
  LOG_SENSOR("  ", "Current", current_);
  LOG_SENSOR("  ", "Temperature", temperature_);
  LOG_SENSOR("  ", "State of Charge", soc_);
  LOG_SENSOR("  ", "Time to Go", time_to_go_);
  LOG_BINARY_SENSOR("  ", "Contactor", contactor_);
  LOG_BINARY_SENSOR("  ", "Alarm", alarm_);
  LOG_BINARY_SENSOR("  ", "Low Voltage Alarm", low_voltage_);
  LOG_BINARY_SENSOR("  ", "High Voltage Alarm", high_voltage_);
}

void VictronVecan::on_frame(uint32_t can_id, bool rtr, std::vector<uint8_t> &data) {
  if (rtr || data.empty()) return;

  uint32_t pgn = pgn_from_can_id(can_id);

  // Fast-packet PGNs need reassembly (126996, 127506 can be multi-frame)
  std::vector<uint8_t> payload;
  bool is_fast = (pgn == PGN_PRODUCT_INFO || pgn == PGN_DC_STATUS);

  if (is_fast) {
    if (!reassemble_fast_packet(pgn, data, payload)) return;
  } else {
    payload = data;
  }

  switch (pgn) {
    case PGN_BATTERY_STATUS:
      parse_battery_status(payload);
      break;
    case PGN_DC_STATUS:
      parse_dc_detailed_status(payload);
      break;
    case PGN_SWITCH_BANK:
      parse_switch_bank_status(payload);
      break;
    case PGN_PRODUCT_INFO:
      parse_product_info(payload);
      break;
    default:
      break;
  }
}

// PGN 127508 — Battery Status
// Byte 0-1: Instance + SID
// Byte 2-3: Voltage  (0.01 V/bit)
// Byte 4-5: Current  (0.1 A/bit, signed)
// Byte 6-7: Temperature (0.01 K/bit)
void VictronVecan::parse_battery_status(std::vector<uint8_t> &d) {
  if (d.size() < 8) return;

  if (voltage_) {
    uint16_t raw = le16(d, 2);
    if (raw != 0xFFFF) voltage_->publish_state(raw * 0.01f);
  }
  if (current_) {
    int16_t raw = le16s(d, 4);
    if (raw != (int16_t) 0x7FFF) current_->publish_state(raw * 0.1f);
  }
  if (temperature_) {
    uint16_t raw = le16(d, 6);
    if (raw != 0xFFFF) temperature_->publish_state(raw * 0.01f - 273.15f);
  }
}

// PGN 127506 — DC Detailed Status
// Byte 0:   SID
// Byte 1:   Connection number
// Byte 2:   DC type
// Byte 3:   State of charge (0.4 %/bit, 0-250 = 0-100%)
// Byte 4-5: Time remaining (min, 0.004 min/bit)
// Byte 6-7: Ripple voltage (0.001 V/bit)
void VictronVecan::parse_dc_detailed_status(std::vector<uint8_t> &d) {
  if (d.size() < 6) return;

  if (soc_) {
    uint8_t raw = d[3];
    if (raw != 0xFF) soc_->publish_state(raw * 0.4f);
  }
  if (time_to_go_) {
    uint16_t raw = le16(d, 4);
    if (raw != 0xFFFF) time_to_go_->publish_state(raw * 0.004f);
  }
}

// PGN 127501 — Switch Bank Status
// Byte 0:   Instance
// Byte 1-2: Switch bank (2 bits per switch, packed)
//   Bits 0-1: Switch 1 = Contactor (0=off, 1=on, 2=error, 3=unavailable)
//   Bits 2-3: Switch 2 = Alarm
//   Bits 4-5: Switch 3 = Low voltage alarm
//   Bits 6-7: Switch 4 = High voltage alarm
void VictronVecan::parse_switch_bank_status(std::vector<uint8_t> &d) {
  if (d.size() < 2) return;

  uint8_t bank = d[1];
  auto bit_on = [](uint8_t val, int shift) -> bool {
    return ((val >> shift) & 0x03) == 1;
  };

  if (contactor_)   contactor_->publish_state(bit_on(bank, 0));
  if (alarm_)       alarm_->publish_state(bit_on(bank, 2));
  if (low_voltage_) low_voltage_->publish_state(bit_on(bank, 4));
  if (high_voltage_) high_voltage_->publish_state(bit_on(bank, 6));
}

// PGN 126996 — Product Information (fast-packet, multi-frame)
// Byte 0-1: NMEA 2000 DB version
// Byte 2-3: Product code
// Byte 4-35: Model ID (32 bytes ASCII)
// Byte 36-67: Software version (32 bytes ASCII)
void VictronVecan::parse_product_info(std::vector<uint8_t> &d) {
  if (d.size() < 36) return;
  if (!product_name_) return;

  std::string name(d.begin() + 4, d.begin() + 36);
  // Trim null bytes and spaces
  name.erase(name.find_last_not_of('\0') + 1);
  name.erase(name.find_last_not_of(' ') + 1);
  if (!name.empty()) product_name_->publish_state(name);
}

// NMEA2000 fast-packet reassembly
// Frame 0: byte 0 = sequence counter (high 3 bits) + frame counter (low 5 bits = 0)
//          byte 1 = total bytes
//          bytes 2-7 = first 6 data bytes
// Frame N: byte 0 = sequence counter + frame counter N
//          bytes 1-7 = next 7 data bytes
bool VictronVecan::reassemble_fast_packet(uint32_t pgn, std::vector<uint8_t> &frame,
                                           std::vector<uint8_t> &out) {
  if (frame.size() < 2) return false;

  uint8_t frame_counter = frame[0] & 0x1F;
  uint8_t seq_id = (frame[0] >> 5) & 0x07;

  auto &fp = fast_packets_[pgn];

  if (frame_counter == 0) {
    // First frame
    fp.sequence_id = seq_id;
    fp.total_frames = 0;
    fp.received_frames = 0;
    uint8_t total_bytes = frame[1];
    fp.data.assign(total_bytes, 0xFF);
    size_t copy_len = std::min((size_t) 6, frame.size() - 2);
    std::copy(frame.begin() + 2, frame.begin() + 2 + copy_len, fp.data.begin());
    fp.received_frames = 1;
    fp.total_frames = (total_bytes + 5) / 7;  // rough estimate
    if (total_bytes <= 6) {
      out = fp.data;
      return true;
    }
    return false;
  }

  // Subsequent frames
  if (fp.data.empty() || fp.sequence_id != seq_id) return false;

  size_t offset = 6 + (frame_counter - 1) * 7;
  size_t copy_len = std::min((size_t) 7, frame.size() - 1);
  copy_len = std::min(copy_len, fp.data.size() - offset);
  if (copy_len == 0) return false;

  std::copy(frame.begin() + 1, frame.begin() + 1 + copy_len, fp.data.begin() + offset);
  fp.received_frames++;

  // Check if all bytes are filled (no 0xFF remaining, or frame counter matches expected)
  size_t expected_frames = (fp.data.size() + 5) / 7;
  if (fp.received_frames >= expected_frames) {
    out = fp.data;
    fp.data.clear();
    return true;
  }
  return false;
}

}  // namespace victron_vecan
}  // namespace esphome
