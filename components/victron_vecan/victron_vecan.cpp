#include "victron_vecan.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <cmath>

#include <algorithm>

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan";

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
  // Only poll registers that feed a configured sensor
  vreg_poll_list_.clear();
  if (soc_vreg_) vreg_poll_list_.push_back(VREG_SOC);
  if (ttg_vreg_) vreg_poll_list_.push_back(VREG_TIME_TO_GO);
  if (min_cell_v_ || max_cell_v_) vreg_poll_list_.push_back(VREG_MIN_MAX_CELL_V);
  if (cumulative_ah_) vreg_poll_list_.push_back(VREG_HIST_CUMULATIVE_AH);
  if (hist_min_voltage_) vreg_poll_list_.push_back(VREG_HIST_MIN_VOLTAGE);
  if (allow_charge_ || allow_discharge_) vreg_poll_list_.push_back(VREG_BMS_FLAGS);
  vreg_poll_list_.push_back(VREG_DEVICE_STATE);
  for (uint16_t reg : extra_poll_registers_) {
    if (std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), reg) == vreg_poll_list_.end())
      vreg_poll_list_.push_back(reg);
  }
  setup_done_ = true;

  // Receive all frames unfiltered; NMEA2000 / VE.Can uses 29-bit extended IDs only.
  canbus_->add_callback([this](uint32_t can_id, bool extended_id, bool rtr, const std::vector<uint8_t> &data) {
    if (!extended_id)
      return;
    this->on_frame(can_id, rtr, data);
  });

  ESP_LOGCONFIG(TAG, "VictronVecan setup complete, polling %u VREGs every %u ms",
                (unsigned) vreg_poll_list_.size(), (unsigned) get_update_interval());
}

// ---------------------------------------------------------------------------
// Periodic VREG polling (PollingComponent::update)
// ---------------------------------------------------------------------------

void VictronVecan::update() {
  // Start a new cycle: every register in the list is requested once,
  // spaced by VREG_TX_SPACING_MS (sent from loop()).
  if (vreg_poll_list_.empty()) return;
  poll_next_ = 0;
  poll_active_ = true;
}

void VictronVecan::loop() {
  const uint32_t now = millis();

  if (poll_active_ && now - last_tx_ms_ >= VREG_TX_SPACING_MS) {
    if (poll_next_ < vreg_poll_list_.size()) {
      // If we've seen a frame from the BMS, target it directly; else broadcast
      send_vreg_request(bms_src_addr_, vreg_poll_list_[poll_next_++]);
      last_tx_ms_ = now;
    }
    if (poll_next_ >= vreg_poll_list_.size()) poll_active_ = false;
  }

  if (bms_online_ && bms_timeout_ms_ > 0 && now - last_rx_ms_ > bms_timeout_ms_) {
    set_bms_offline();
  }
}

// ---------------------------------------------------------------------------
// BMS presence
// ---------------------------------------------------------------------------

void VictronVecan::mark_bms_seen(uint8_t src) {
  last_rx_ms_ = millis();
  if (bms_src_addr_ == VECAN_BROADCAST) {
    bms_src_addr_ = src;
    ESP_LOGI(TAG, "Discovered BMS at CAN address 0x%02X", src);
  }
  if (!bms_online_) {
    bms_online_ = true;
    ESP_LOGI(TAG, "BMS online");
  }
}

void VictronVecan::set_bms_offline() {
  bms_online_ = false;
  bms_src_addr_ = VECAN_BROADCAST;  // re-discover, the BMS may come back with another address
  fast_packets_.clear();
  ESP_LOGW(TAG, "No frames from the BMS for %u ms, values set to unknown", (unsigned) bms_timeout_ms_);

  for (auto *s : {voltage_, current_, temperature_, soc_, time_to_go_, soc_vreg_, ttg_vreg_,
                  min_cell_v_, max_cell_v_, cumulative_ah_, hist_min_voltage_}) {
    if (s != nullptr) s->publish_state(NAN);
  }
  for (auto *b : {contactor_, alarm_, low_voltage_, high_voltage_, allow_charge_, allow_discharge_}) {
    if (b != nullptr) b->invalidate_state();
  }
  for (auto &listener : offline_listeners_) listener();
}

// ---------------------------------------------------------------------------
// VREG request
// ---------------------------------------------------------------------------

void VictronVecan::send_vreg_request(uint8_t dest, uint16_t vreg_id) {
  std::vector<uint8_t> frame = {
    VREG_MFR_LOW,
    VREG_MFR_HIGH,
    (uint8_t) (VREG_CMD_REQUEST & 0xFF),
    (uint8_t) (VREG_CMD_REQUEST >> 8),
    (uint8_t) (vreg_id & 0xFF),
    (uint8_t) (vreg_id >> 8),
    0xFF,
    0xFF,
  };

  // CAN-ID: priority=7, PGN=0xEF00, dest, src
  uint32_t can_id = 0x1CEF0000
                  | ((uint32_t) dest << 8)
                  | VECAN_SRC_ADDR;

  ESP_LOGV(TAG, "VREG request 0x%04X -> dest 0x%02X (CAN-ID 0x%08X)", vreg_id, dest, (unsigned) can_id);
  canbus_->send_data(can_id, true, frame);
}

void VictronVecan::add_poll_register(uint16_t vreg_id) {
  if (std::find(extra_poll_registers_.begin(), extra_poll_registers_.end(), vreg_id) == extra_poll_registers_.end())
    extra_poll_registers_.push_back(vreg_id);
  // Platforms set up after the hub: add directly to the active list
  if (setup_done_ &&
      std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), vreg_id) == vreg_poll_list_.end())
    vreg_poll_list_.push_back(vreg_id);
}

bool VictronVecan::write_vreg(uint16_t vreg_id, uint32_t value, uint8_t len) {
  // Commands must be addressed to a specific node (VE.Can-registers-public.pdf, "Changing a value")
  if (bms_src_addr_ == VECAN_BROADCAST) {
    ESP_LOGW(TAG, "Cannot write VREG 0x%04X: BMS address not known yet", vreg_id);
    return false;
  }
  std::vector<uint8_t> frame = {VREG_MFR_LOW, VREG_MFR_HIGH, (uint8_t) (vreg_id & 0xFF), (uint8_t) (vreg_id >> 8),
                                0x00, 0x00, 0x00, 0x00};
  for (uint8_t i = 0; i < len && i < 4; i++) frame[4 + i] = (uint8_t) (value >> (8 * i));

  uint32_t can_id = 0x1CEF0000 | ((uint32_t) bms_src_addr_ << 8) | VECAN_SRC_ADDR;
  ESP_LOGD(TAG, "VREG write 0x%04X = 0x%X -> 0x%02X", vreg_id, (unsigned) value, bms_src_addr_);
  canbus_->send_data(can_id, true, frame);
  return true;
}

void VictronVecan::drop_unsupported_vreg(uint16_t vreg_id) {
  auto it = std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), vreg_id);
  if (it == vreg_poll_list_.end()) return;
  // keep a running cycle pointing at the same next register
  if ((size_t) (it - vreg_poll_list_.begin()) < poll_next_) poll_next_--;
  vreg_poll_list_.erase(it);
  ESP_LOGW(TAG, "BMS does not support VREG 0x%04X, polling for it stopped", vreg_id);
}

// ---------------------------------------------------------------------------
// Incoming frame dispatcher
// ---------------------------------------------------------------------------

void VictronVecan::on_frame(uint32_t can_id, bool rtr, const std::vector<uint8_t> &data) {
  if (rtr || data.empty()) return;

  uint32_t pgn = pgn_from_can_id(can_id);
  uint8_t  src = src_from_can_id(can_id);

  // Learn the BMS address and refresh its presence from the PGNs it broadcasts
  if (pgn == PGN_BATTERY_STATUS || pgn == PGN_DC_STATUS || pgn == PGN_SWITCH_BANK) {
    mark_bms_seen(src);
  }

  switch (pgn) {
    case PGN_BATTERY_STATUS: parse_battery_status(data);      return;
    case PGN_SWITCH_BANK:    parse_switch_bank_status(data);  return;
    case PGN_VREG:           parse_vreg_response(src, data);  return;
    case PGN_DC_STATUS:
    case PGN_PRODUCT_INFO:
      break;  // fast-packet PGNs, reassembled below
    default:
      return;
  }

  std::vector<uint8_t> payload;
  if (!reassemble_fast_packet(pgn, data, payload)) return;

  if (pgn == PGN_DC_STATUS) {
    parse_dc_detailed_status(payload);
  } else {
    parse_product_info(payload);
  }
}

// ---------------------------------------------------------------------------
// VREG response parser
// ---------------------------------------------------------------------------

void VictronVecan::parse_vreg_response(uint8_t src, const std::vector<uint8_t> &d) {
  if (d.size() < 8) return;
  if (d[0] != VREG_MFR_LOW || d[1] != VREG_MFR_HIGH) return;

  uint16_t vreg = le16(d, 2);

  // Requests (our own or another node's) carry regId 0x0001 — not a value.
  if (vreg == VREG_CMD_REQUEST) return;

  // Only frames from the BMS are of interest (another node could answer too)
  if (bms_src_addr_ != VECAN_BROADCAST && src != bms_src_addr_) return;

  for (auto &listener : vreg_listeners_) listener(vreg, d);

  // NACK: bytes 4-5 = register, bytes 6-7 = error code
  if (vreg == VREG_CMD_ACK) {
    uint16_t nack_reg = le16(d, 4);
    uint16_t code = le16(d, 6);
    ESP_LOGD(TAG, "VREG 0x%04X rejected by 0x%02X, code 0x%04X", nack_reg, src, code);
    // High byte 0x80 = "VREGs not supported" (low byte may carry extra info)
    if ((code & 0xFF00) == VREG_ERR_NOT_SUPPORTED) drop_unsupported_vreg(nack_reg);
    return;
  }

  uint16_t v16 = le16(d, 4);
  int32_t  s32 = (int32_t) le32(d, 4);

  ESP_LOGV(TAG, "VREG response 0x%04X = 0x%08X (from 0x%02X)", vreg, (unsigned) le32(d, 4), src);

  switch (vreg) {
    case VREG_SOC:
      // un16, 0.01 % per bit → range 0–10000
      if (v16 != 0xFFFF && soc_vreg_) soc_vreg_->publish_state(v16 * 0.01f);
      break;

    case VREG_TIME_TO_GO:
      // un16, minutes
      if (v16 != 0xFFFF && ttg_vreg_) ttg_vreg_->publish_state((float) v16);
      break;

    case VREG_MIN_MAX_CELL_V: {
      // un16 min + un16 max, 0.01 V per bit, 0xFFFF = not available
      uint16_t vmin = v16;
      uint16_t vmax = le16(d, 6);
      if (vmin != 0xFFFF && min_cell_v_) min_cell_v_->publish_state(vmin * 0.01f);
      if (vmax != 0xFFFF && max_cell_v_) max_cell_v_->publish_state(vmax * 0.01f);
      break;
    }

    case VREG_HIST_CUMULATIVE_AH:
      // sn32, 0.1 Ah
      if (cumulative_ah_) cumulative_ah_->publish_state(s32 * 0.1f);
      break;

    case VREG_HIST_MIN_VOLTAGE:
      // sn32, 0.01 V
      if (hist_min_voltage_) hist_min_voltage_->publish_state(s32 * 0.01f);
      break;

    case VREG_BMS_FLAGS: {
      // un32 bitfield; bit 25 = allowed to charge, bit 26 = allowed to discharge
      uint32_t flags = le32(d, 4);
      ESP_LOGD(TAG, "BMS flags: 0x%08X", (unsigned) flags);
      if (allow_charge_) allow_charge_->publish_state((flags & BMS_FLAG_ALLOWED_TO_CHARGE) != 0);
      if (allow_discharge_) allow_discharge_->publish_state((flags & BMS_FLAG_ALLOWED_TO_DISCHARGE) != 0);
      break;
    }

    case VREG_DEVICE_STATE:
      ESP_LOGD(TAG, "BMS device state: 0x%02X", d[4]);
      break;

    default:
      ESP_LOGV(TAG, "Unhandled VREG 0x%04X", vreg);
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
void VictronVecan::parse_battery_status(const std::vector<uint8_t> &d) {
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

// PGN 127506 — DC Detailed Status (fast-packet, 11 bytes, canboat field order)
// Byte 0:    SID
// Byte 1:    Instance
// Byte 2:    DC Type
// Byte 3:    State of Charge (1 %/bit, 0xFF = n/a)
// Byte 4:    State of Health (1 %/bit, skip)
// Byte 5-6:  Time Remaining (60 s/bit, 0xFFFF = n/a)
// Byte 7-8:  Ripple Voltage (0.001 V/bit, skip)
// Byte 9-10: Remaining capacity (Ah, skip)
void VictronVecan::parse_dc_detailed_status(const std::vector<uint8_t> &d) {
  if (d.size() < 7) return;

  if (soc_) {
    uint8_t raw = d[3];
    if (raw <= 100) soc_->publish_state((float) raw);
  }
  if (time_to_go_) {
    uint16_t raw = le16(d, 5);
    if (raw < 0xFFFD) time_to_go_->publish_state((float) raw);
  }
}

// PGN 127501 — Switch Bank Status
// Byte 0: Instance
// Byte 1: Switch bank (2 bits per switch)
//   Bits 0-1: Contactor  (1=on)
//   Bits 2-3: Alarm
//   Bits 4-5: Low voltage alarm
//   Bits 6-7: High voltage alarm
void VictronVecan::parse_switch_bank_status(const std::vector<uint8_t> &d) {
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
void VictronVecan::parse_product_info(const std::vector<uint8_t> &d) {
  if (d.size() < 36 || !product_name_) return;

  std::string name(d.begin() + 4, d.begin() + 36);
  name.erase(name.find_last_not_of('\0') + 1);
  name.erase(name.find_last_not_of(' ') + 1);
  if (!name.empty()) product_name_->publish_state(name);
}

// ---------------------------------------------------------------------------
// NMEA2000 fast-packet reassembly
// Frame 0: byte 0 = sequence (bits 5-7) + frame counter 0 (bits 0-4)
//          byte 1 = total payload length, bytes 2-7 = first 6 payload bytes
// Frame N: byte 0 = sequence + frame counter N, bytes 1-7 = next 7 payload bytes
// ---------------------------------------------------------------------------

bool VictronVecan::reassemble_fast_packet(uint32_t pgn, const std::vector<uint8_t> &frame,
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
    size_t copy_len = std::min({(size_t) 6, frame.size() - 2, (size_t) total_bytes});
    std::copy(frame.begin() + 2, frame.begin() + 2 + copy_len, fp.data.begin());
    // 6 bytes in frame 0, 7 bytes in each following frame
    fp.total_frames = total_bytes <= 6 ? 1 : 1 + (total_bytes - 6 + 6) / 7;
    if (total_bytes <= 6) {
      out = fp.data;
      fp.data.clear();
      return true;
    }
    return false;
  }

  if (fp.data.empty() || fp.sequence_id != seq_id) return false;

  size_t offset = 6 + (size_t) (frame_counter - 1) * 7;
  if (offset >= fp.data.size()) return false;  // frame counter beyond announced length
  size_t copy_len = std::min((size_t) 7, frame.size() - 1);
  copy_len        = std::min(copy_len, fp.data.size() - offset);

  std::copy(frame.begin() + 1, frame.begin() + 1 + copy_len, fp.data.begin() + offset);
  fp.received_frames++;

  if (fp.received_frames >= fp.total_frames) {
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
  ESP_LOGCONFIG(TAG, "  VREG poll interval: %u ms", (unsigned) get_update_interval());
  ESP_LOGCONFIG(TAG, "  VREG poll list: %u registers", (unsigned) vreg_poll_list_.size());
  ESP_LOGCONFIG(TAG, "  BMS timeout: %u ms", (unsigned) bms_timeout_ms_);
  LOG_SENSOR("  ", "Voltage", voltage_);
  LOG_SENSOR("  ", "Current", current_);
  LOG_SENSOR("  ", "Temperature", temperature_);
  LOG_SENSOR("  ", "SoC (PGN)", soc_);
  LOG_SENSOR("  ", "Time to Go (PGN)", time_to_go_);
  LOG_SENSOR("  ", "SoC (VREG)", soc_vreg_);
  LOG_SENSOR("  ", "Time to Go (VREG)", ttg_vreg_);
  LOG_SENSOR("  ", "Min Cell Voltage", min_cell_v_);
  LOG_SENSOR("  ", "Max Cell Voltage", max_cell_v_);
  LOG_SENSOR("  ", "Cumulative Ah Drawn", cumulative_ah_);
  LOG_SENSOR("  ", "History Min Voltage", hist_min_voltage_);
  LOG_BINARY_SENSOR("  ", "Contactor", contactor_);
  LOG_BINARY_SENSOR("  ", "Alarm", alarm_);
  LOG_BINARY_SENSOR("  ", "Low Voltage Alarm", low_voltage_);
  LOG_BINARY_SENSOR("  ", "High Voltage Alarm", high_voltage_);
  LOG_BINARY_SENSOR("  ", "Allow Charge", allow_charge_);
  LOG_BINARY_SENSOR("  ", "Allow Discharge", allow_discharge_);
  LOG_TEXT_SENSOR("  ", "Product Name", product_name_);
}

}  // namespace victron_vecan
}  // namespace esphome
