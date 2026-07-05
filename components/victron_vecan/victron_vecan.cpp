#include "victron_vecan.h"
#include "esphome/core/log.h"

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan";

void VictronVecanFrameAction::play(const std::vector<uint8_t> &data, const uint32_t &can_id, const bool &rtr) {
  auto d = data;  // mutable copy for on_frame
  parent_->on_frame(can_id, rtr, d);
}

static uint16_t le16(const std::vector<uint8_t> &d, size_t offset) {
  return (uint16_t) d[offset] | ((uint16_t) d[offset + 1] << 8);
}

static int16_t le16s(const std::vector<uint8_t> &d, size_t offset) {
  return (int16_t) le16(d, offset);
}

static uint32_t le32(const std::vector<uint8_t> &d, size_t offset) {
  return (uint32_t) d[offset]
       | ((uint32_t) d[offset + 1] << 8)
       | ((uint32_t) d[offset + 2] << 16)
       | ((uint32_t) d[offset + 3] << 24);
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------

void VictronVecan::setup() {
  vreg_poll_list_ = {
    VREG_SOC,
    VREG_TIME_TO_GO,
    VREG_MIN_CELL_V,
    VREG_MAX_CELL_V,
    VREG_ALLOW_CHARGE,
    VREG_ALLOW_DISCHARGE,
    VREG_DEVICE_STATE,
  };

  // CanbusTrigger(parent, can_id, can_id_mask, use_extended_id)
  // mask=0 / id=0 → alle Frames empfangen; extended=true für 29-Bit VE.CAN IDs
  auto *trigger = new canbus::CanbusTrigger(canbus_, 0, 0, true);
  auto *automation = new Automation<std::vector<uint8_t>, uint32_t, bool>(trigger);
  automation->add_actions({new VictronVecanFrameAction(this)});
  canbus_->add_trigger(trigger);

  ESP_LOGCONFIG(TAG, "VictronVecan setup complete, polling %d VREGs every %u ms",
                vreg_poll_list_.size(), get_update_interval());
}

// ---------------------------------------------------------------------------
// Periodic VREG polling (PollingComponent::update)
// ---------------------------------------------------------------------------

void VictronVecan::update() {
  if (vreg_poll_list_.empty()) return;

  // Send one VREG request per update() cycle (round-robin through the list)
  uint16_t vreg = vreg_poll_list_[vreg_poll_index_];
  vreg_poll_index_ = (vreg_poll_index_ + 1) % vreg_poll_list_.size();

  // If we've seen a frame from the BMS, target it directly; else broadcast
  uint8_t dest = (bms_src_addr_ != VECAN_BROADCAST) ? bms_src_addr_ : VECAN_BROADCAST;
  send_vreg_request(dest, vreg);
}

// ---------------------------------------------------------------------------
// VREG request
// ---------------------------------------------------------------------------

void VictronVecan::send_vreg_request(uint8_t dest, uint16_t vreg_id) {
  std::vector<uint8_t> frame = {
    VREG_MFR_LOW,
    VREG_MFR_HIGH,
    VREG_CMD_READ,
    0x00,
    (uint8_t)(vreg_id & 0xFF),
    (uint8_t)(vreg_id >> 8),
    0xFF,
    0xFF,
  };

  // CAN-ID: priority=7, PGN=0xEF00, dest, src
  uint32_t can_id = 0x1CEF0000
                  | ((uint32_t) dest << 8)
                  | VECAN_SRC_ADDR;

  ESP_LOGV(TAG, "VREG request 0x%04X -> dest 0x%02X (CAN-ID 0x%08X)", vreg_id, dest, can_id);
  canbus_->send_data(can_id, true, frame);
}

// ---------------------------------------------------------------------------
// Incoming frame dispatcher
// ---------------------------------------------------------------------------

void VictronVecan::on_frame(uint32_t can_id, bool rtr, std::vector<uint8_t> &data) {
  if (rtr || data.empty()) return;

  uint32_t pgn = pgn_from_can_id(can_id);
  uint8_t  src = src_from_can_id(can_id);

  // Learn BMS source address from any broadcast PGN it sends
  if (pgn == PGN_BATTERY_STATUS || pgn == PGN_DC_STATUS || pgn == PGN_SWITCH_BANK) {
    if (bms_src_addr_ == VECAN_BROADCAST) {
      bms_src_addr_ = src;
      ESP_LOGI(TAG, "Discovered BMS at CAN address 0x%02X", src);
    }
  }

  // Fast-packet reassembly for multi-frame PGNs
  std::vector<uint8_t> payload;
  bool needs_reassembly = (pgn == PGN_PRODUCT_INFO || pgn == PGN_DC_STATUS);

  if (needs_reassembly) {
    if (!reassemble_fast_packet(pgn, data, payload)) return;
  } else {
    payload = data;
  }

  switch (pgn) {
    case PGN_BATTERY_STATUS: parse_battery_status(payload);      break;
    case PGN_DC_STATUS:      parse_dc_detailed_status(payload);  break;
    case PGN_SWITCH_BANK:    parse_switch_bank_status(payload);  break;
    case PGN_PRODUCT_INFO:   parse_product_info(payload);        break;
    case PGN_VREG:           parse_vreg_response(src, payload);  break;
    default:                                                      break;
  }
}

// ---------------------------------------------------------------------------
// VREG response parser
// ---------------------------------------------------------------------------

void VictronVecan::parse_vreg_response(uint8_t src, std::vector<uint8_t> &d) {
  if (d.size() < 8) return;
  if (d[0] != VREG_MFR_LOW || d[1] != VREG_MFR_HIGH) return;

  // Byte 2 of a request = 0x01 (CMD_READ); in a response it echoes the register low byte.
  // Skip frames that are our own outgoing requests reflected back.
  if (d[2] == VREG_CMD_READ) return;

  uint16_t vreg  = d[2] | ((uint16_t) d[3] << 8);
  uint32_t value = le32(d, 4);

  ESP_LOGV(TAG, "VREG response 0x%04X = 0x%08X (from 0x%02X)", vreg, value, src);

  switch (vreg) {
    case VREG_SOC:
      // un16, 0.01 % per bit → range 0–10000
      if (value != 0xFFFF && soc_vreg_) soc_vreg_->publish_state(value * 0.01f);
      break;

    case VREG_TIME_TO_GO:
      // un16, minutes
      if (value != 0xFFFF && ttg_vreg_) ttg_vreg_->publish_state((float)(uint16_t) value);
      break;

    case VREG_MIN_CELL_V:
      // un16, 0.01 V per bit
      if (value != 0xFFFF && min_cell_v_) min_cell_v_->publish_state(value * 0.01f);
      break;

    case VREG_MAX_CELL_V:
      // un16, 0.01 V per bit
      if (value != 0xFFFF && max_cell_v_) max_cell_v_->publish_state(value * 0.01f);
      break;

    case VREG_ALLOW_CHARGE:
      if (allow_charge_) allow_charge_->publish_state((value & 0xFF) == 1);
      break;

    case VREG_ALLOW_DISCHARGE:
      if (allow_discharge_) allow_discharge_->publish_state((value & 0xFF) == 1);
      break;

    case VREG_DEVICE_STATE:
      ESP_LOGD(TAG, "BMS device state: 0x%02X", (uint8_t) value);
      break;

    default:
      ESP_LOGV(TAG, "Unhandled VREG 0x%04X = 0x%08X", vreg, value);
      break;
  }
}

// ---------------------------------------------------------------------------
// PGN parsers
// ---------------------------------------------------------------------------

// PGN 127508 — Battery Status (canboat field order)
// Byte 0:   Battery Instance
// Byte 1-2: Voltage  (0.01 V/bit)
// Byte 3-4: Current  (0.1 A/bit, signed)
// Byte 5-6: Temperature (0.01 K/bit)
// Byte 7:   SID
void VictronVecan::parse_battery_status(std::vector<uint8_t> &d) {
  if (d.size() < 7) return;

  if (voltage_) {
    uint16_t raw = le16(d, 1);
    if (raw != 0xFFFF) voltage_->publish_state(raw * 0.01f);
  }
  if (current_) {
    int16_t raw = le16s(d, 3);
    if (raw != (int16_t) 0x7FFF) current_->publish_state(raw * 0.1f);
  }
  if (temperature_) {
    uint16_t raw = le16(d, 5);
    if (raw != 0xFFFF) temperature_->publish_state(raw * 0.01f - 273.15f);
  }
}

// PGN 127506 — DC Detailed Status (fast-packet, canboat field order)
// Byte 0:   SID
// Byte 1:   DC Type (bits 0-3) | Instance (bits 4-7)
// Byte 2-3: State of Charge (0.004 %/bit)
// Byte 4-5: State of Health (0.004 %/bit, skip)
// Byte 6-7: Time Remaining (1 min/bit)
// Byte 8-9: Ripple Voltage (0.001 V/bit, skip)
void VictronVecan::parse_dc_detailed_status(std::vector<uint8_t> &d) {
  if (d.size() < 8) return;

  if (soc_) {
    uint16_t raw = le16(d, 2);
    if (raw != 0xFFFF) soc_->publish_state(raw * 0.004f);
  }
  if (time_to_go_) {
    uint16_t raw = le16(d, 6);
    if (raw != 0xFFFF) time_to_go_->publish_state((float) raw);
  }
}

// PGN 127501 — Switch Bank Status
// Byte 0: Instance
// Byte 1: Switch bank (2 bits per switch)
//   Bits 0-1: Contactor  (1=on)
//   Bits 2-3: Alarm
//   Bits 4-5: Low voltage alarm
//   Bits 6-7: High voltage alarm
void VictronVecan::parse_switch_bank_status(std::vector<uint8_t> &d) {
  if (d.size() < 2) return;

  uint8_t bank = d[1];
  auto bit_on = [](uint8_t val, int shift) -> bool {
    return ((val >> shift) & 0x03) == 1;
  };

  if (contactor_)    contactor_->publish_state(bit_on(bank, 0));
  if (alarm_)        alarm_->publish_state(bit_on(bank, 2));
  if (low_voltage_)  low_voltage_->publish_state(bit_on(bank, 4));
  if (high_voltage_) high_voltage_->publish_state(bit_on(bank, 6));
}

// PGN 126996 — Product Information (fast-packet)
// Byte 4-35: Model ID (32 bytes ASCII)
void VictronVecan::parse_product_info(std::vector<uint8_t> &d) {
  if (d.size() < 36 || !product_name_) return;

  std::string name(d.begin() + 4, d.begin() + 36);
  name.erase(name.find_last_not_of('\0') + 1);
  name.erase(name.find_last_not_of(' ') + 1);
  if (!name.empty()) product_name_->publish_state(name);
}

// ---------------------------------------------------------------------------
// NMEA2000 fast-packet reassembly
// ---------------------------------------------------------------------------

bool VictronVecan::reassemble_fast_packet(uint32_t pgn, std::vector<uint8_t> &frame,
                                           std::vector<uint8_t> &out) {
  if (frame.size() < 2) return false;

  uint8_t frame_counter = frame[0] & 0x1F;
  uint8_t seq_id        = (frame[0] >> 5) & 0x07;
  auto &fp = fast_packets_[pgn];

  if (frame_counter == 0) {
    fp.sequence_id     = seq_id;
    fp.received_frames = 1;
    uint8_t total_bytes = frame[1];
    fp.data.assign(total_bytes, 0xFF);
    size_t copy_len = std::min((size_t) 6, frame.size() - 2);
    std::copy(frame.begin() + 2, frame.begin() + 2 + copy_len, fp.data.begin());
    if (total_bytes <= 6) { out = fp.data; return true; }
    return false;
  }

  if (fp.data.empty() || fp.sequence_id != seq_id) return false;

  size_t offset   = 6 + (frame_counter - 1) * 7;
  size_t copy_len = std::min((size_t) 7, frame.size() - 1);
  copy_len        = std::min(copy_len, fp.data.size() - offset);
  if (copy_len == 0) return false;

  std::copy(frame.begin() + 1, frame.begin() + 1 + copy_len, fp.data.begin() + offset);
  fp.received_frames++;

  size_t expected_frames = (fp.data.size() + 5) / 7;
  if (fp.received_frames >= expected_frames) {
    out = fp.data;
    fp.data.clear();
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------

void VictronVecan::dump_config() {
  ESP_LOGCONFIG(TAG, "Victron VE.CAN:");
  ESP_LOGCONFIG(TAG, "  VREG poll interval: %u ms", get_update_interval());
  ESP_LOGCONFIG(TAG, "  VREG poll list: %d registers", vreg_poll_list_.size());
  LOG_SENSOR("  ", "Voltage", voltage_);
  LOG_SENSOR("  ", "Current", current_);
  LOG_SENSOR("  ", "Temperature", temperature_);
  LOG_SENSOR("  ", "SoC (PGN)", soc_);
  LOG_SENSOR("  ", "Time to Go (PGN)", time_to_go_);
  LOG_SENSOR("  ", "SoC (VREG)", soc_vreg_);
  LOG_SENSOR("  ", "Time to Go (VREG)", ttg_vreg_);
  LOG_SENSOR("  ", "Min Cell Voltage", min_cell_v_);
  LOG_SENSOR("  ", "Max Cell Voltage", max_cell_v_);
  LOG_BINARY_SENSOR("  ", "Contactor", contactor_);
  LOG_BINARY_SENSOR("  ", "Alarm", alarm_);
  LOG_BINARY_SENSOR("  ", "Low Voltage Alarm", low_voltage_);
  LOG_BINARY_SENSOR("  ", "High Voltage Alarm", high_voltage_);
  LOG_BINARY_SENSOR("  ", "Allow Charge", allow_charge_);
  LOG_BINARY_SENSOR("  ", "Allow Discharge", allow_discharge_);
}

}  // namespace victron_vecan
}  // namespace esphome
