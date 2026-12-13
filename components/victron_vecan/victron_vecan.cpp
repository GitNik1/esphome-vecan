#include "victron_vecan.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#include <algorithm>
#include <cmath>

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan";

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
  if (product_name_) vreg_poll_list_.push_back(VREG_MODEL_NAME);
  vreg_poll_list_.push_back(VREG_DEVICE_STATE);
  for (uint16_t reg : extra_poll_registers_) {
    if (std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), reg) == vreg_poll_list_.end())
      vreg_poll_list_.push_back(reg);
  }
  setup_done_ = true;

  // ISO NAME: identity from the MAC (21 bits), mixed with the preferred address so
  // several hubs on one ESP get different NAMEs.
  uint8_t mac[6];
  get_mac_address_raw(mac);
  IsoName name;
  name.identity = (((uint32_t) (mac[3] & 0x1F) << 16) | ((uint32_t) mac[4] << 8) | mac[5]) ^ preferred_addr_;
  name.manufacturer = NAME_MANUFACTURER;
  name.function = NAME_FUNCTION;
  name.device_class = NAME_DEVICE_CLASS;
  name.industry_group = NAME_INDUSTRY_GROUP;
  name.arbitrary_address = true;
  iso_name_ = encode_iso_name(name);

  // Receive all frames unfiltered; NMEA2000 / VE.Can uses 29-bit extended IDs only.
  canbus_->add_callback([this](uint32_t can_id, bool extended_id, bool rtr, const std::vector<uint8_t> &data) {
    if (!extended_id)
      return;
    this->on_frame(can_id, rtr, data);
  });
}

// ---------------------------------------------------------------------------
// Periodic work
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
  const bool tx_slot = now - last_tx_ms_ >= VREG_TX_SPACING_MS;

  if (claim_pending_ && tx_slot) {
    send_address_claim();
  } else if (poll_active_ && tx_slot && can_transmit()) {
    // Skip registers the BMS has sent on its own within half a poll interval
    const uint32_t fresh_window = get_update_interval() / 2;
    while (poll_next_ < vreg_poll_list_.size() &&
           vreg_rx_.is_fresh(vreg_poll_list_[poll_next_], now, fresh_window)) {
      ESP_LOGV(TAG, "VREG 0x%04X recently broadcast, not polled", vreg_poll_list_[poll_next_]);
      poll_next_++;
    }
    if (poll_next_ < vreg_poll_list_.size()) {
      // If we've seen a frame from the BMS, target it directly; else broadcast
      send_frame(PGN_VREG, 7, bms_src_addr_, vreg_request_frame(vreg_poll_list_[poll_next_++]));
    }
    if (poll_next_ >= vreg_poll_list_.size()) poll_active_ = false;
  } else if (product_name_ != nullptr && !product_info_received_ && bms_online_ &&
             bms_src_addr_ != VECAN_BROADCAST && tx_slot && can_transmit() &&
             (last_iso_request_ms_ == 0 || now - last_iso_request_ms_ >= ISO_REQUEST_RETRY_MS)) {
    // Ask the BMS for its product information until it has been received
    ESP_LOGD(TAG, "ISO request for PGN %u -> 0x%02X", (unsigned) PGN_PRODUCT_INFO, bms_src_addr_);
    send_frame(PGN_ISO_REQUEST, 6, bms_src_addr_, iso_request_frame(PGN_PRODUCT_INFO));
    last_iso_request_ms_ = now;
  }

  if (bms_online_ && bms_timeout_ms_ > 0 && now - last_rx_ms_ > bms_timeout_ms_) {
    set_bms_offline();
  }
}

void VictronVecan::send_frame(uint32_t pgn, uint8_t priority, uint8_t dest, const std::vector<uint8_t> &data) {
  uint32_t can_id = make_can_id(priority, pgn, dest, own_addr_);
  canbus_->send_data(can_id, true, data);
  last_tx_ms_ = millis();
}

// ---------------------------------------------------------------------------
// ISO address claim (PGN 60928)
// ---------------------------------------------------------------------------

void VictronVecan::send_address_claim() {
  claim_pending_ = false;
  if (own_addr_ == VECAN_NULL_ADDR) {
    // "Cannot claim": announce the NAME from the null address, then stay silent
    canbus_->send_data(make_can_id(6, PGN_ADDRESS_CLAIM, VECAN_BROADCAST, VECAN_NULL_ADDR), true,
                       iso_name_frame(iso_name_));
    last_tx_ms_ = millis();
    return;
  }
  ESP_LOGD(TAG, "Claiming CAN address 0x%02X", own_addr_);
  send_frame(PGN_ADDRESS_CLAIM, 6, VECAN_BROADCAST, iso_name_frame(iso_name_));
  claim_sent_ = true;
}

void VictronVecan::handle_address_claim(uint8_t src, const std::vector<uint8_t> &d) {
  if (d.size() < 8 || src >= VECAN_NULL_ADDR) return;
  uint64_t their_name = iso_name_from_frame(d);
  if (their_name == iso_name_) return;  // our own claim (e.g. echoed by a bridge)
  mark_claimed(src);
  if (src != own_addr_) return;

  if (their_name < iso_name_) {
    // We lose: move to the next address nobody has claimed
    uint8_t old = own_addr_;
    own_addr_ = VECAN_NULL_ADDR;
    for (int i = 1; i < 254; i++) {
      uint8_t candidate = (uint8_t) ((old + i) % 254);
      if (!is_claimed(candidate)) {
        own_addr_ = candidate;
        break;
      }
    }
    if (own_addr_ == VECAN_NULL_ADDR) {
      ESP_LOGE(TAG, "Address 0x%02X taken and no free address left, not transmitting", old);
    } else {
      ESP_LOGW(TAG, "Address 0x%02X claimed by another node, moving to 0x%02X", old, own_addr_);
    }
  }
  // Win or lose: (re)announce our claim
  claim_pending_ = true;
}

void VictronVecan::handle_iso_request(uint8_t dest, const std::vector<uint8_t> &d) {
  if (dest != VECAN_BROADCAST && dest != own_addr_) return;
  if (iso_requested_pgn(d) == PGN_ADDRESS_CLAIM) claim_pending_ = true;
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
    ESP_LOGI(TAG, "BMS 0x%02X online", bms_src_addr_);
  }
}

void VictronVecan::set_bms_offline() {
  bms_online_ = false;
  if (!fixed_bms_addr_) bms_src_addr_ = VECAN_BROADCAST;  // re-discover, the BMS may come back elsewhere
  fast_packets_.clear();
  vreg_rx_.clear();
  product_info_received_ = false;  // ask again after reconnect (could be another device)
  last_iso_request_ms_ = 0;
  if (product_name_) add_poll_register(VREG_MODEL_NAME);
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
// Poll list / writes
// ---------------------------------------------------------------------------

void VictronVecan::add_poll_register(uint16_t vreg_id) {
  if (std::find(extra_poll_registers_.begin(), extra_poll_registers_.end(), vreg_id) == extra_poll_registers_.end())
    extra_poll_registers_.push_back(vreg_id);
  // Platforms set up after the hub: add directly to the active list
  if (setup_done_ &&
      std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), vreg_id) == vreg_poll_list_.end())
    vreg_poll_list_.push_back(vreg_id);
}

void VictronVecan::remove_poll_register(uint16_t vreg_id) {
  auto it = std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), vreg_id);
  if (it == vreg_poll_list_.end()) return;
  // keep a running cycle pointing at the same next register
  if ((size_t) (it - vreg_poll_list_.begin()) < poll_next_) poll_next_--;
  vreg_poll_list_.erase(it);
}

void VictronVecan::drop_unsupported_vreg(uint16_t vreg_id) {
  if (std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), vreg_id) == vreg_poll_list_.end()) return;
  remove_poll_register(vreg_id);
  ESP_LOGW(TAG, "BMS does not support VREG 0x%04X, polling for it stopped", vreg_id);
}

bool VictronVecan::write_vreg(uint16_t vreg_id, uint32_t value, uint8_t len) {
  // Commands must be addressed to a specific node (VE.Can-registers-public.pdf, "Changing a value")
  if (bms_src_addr_ == VECAN_BROADCAST) {
    ESP_LOGW(TAG, "Cannot write VREG 0x%04X: BMS address not known yet", vreg_id);
    return false;
  }
  if (!can_transmit()) {
    ESP_LOGW(TAG, "Cannot write VREG 0x%04X: no own CAN address", vreg_id);
    return false;
  }
  ESP_LOGD(TAG, "VREG write 0x%04X = 0x%X -> 0x%02X", vreg_id, (unsigned) value, bms_src_addr_);
  send_frame(PGN_VREG, 7, bms_src_addr_, vreg_write_frame(vreg_id, value, len));
  return true;
}

// ---------------------------------------------------------------------------
// Incoming frame dispatcher
// ---------------------------------------------------------------------------

void VictronVecan::on_frame(uint32_t can_id, bool rtr, const std::vector<uint8_t> &data) {
  if (rtr || data.empty()) return;

  const uint32_t pgn = pgn_from_can_id(can_id);
  const uint8_t src = src_from_can_id(can_id);
  const uint8_t dest = dest_from_can_id(can_id);

  switch (pgn) {
    case PGN_ADDRESS_CLAIM:
      handle_address_claim(src, data);
      return;
    case PGN_ISO_REQUEST:
      handle_iso_request(dest, data);
      return;
    case PGN_ISO_ACK:
      if (dest == own_addr_ || dest == VECAN_BROADCAST) parse_iso_ack(src, data);
      return;
    default:
      break;
  }

  // Everything below is BMS data: ignore other nodes (other batteries, shunts, ...)
  if (!accept_bms_frame(src)) return;

  switch (pgn) {
    case PGN_BATTERY_STATUS: {
      mark_bms_seen(src);
      BatteryStatus bs;
      if (!decode_battery_status(data, bs)) return;
      if (voltage_ && !std::isnan(bs.voltage)) voltage_->publish_state(bs.voltage);
      if (current_ && !std::isnan(bs.current)) current_->publish_state(bs.current);
      if (temperature_ && !std::isnan(bs.temperature_c)) temperature_->publish_state(bs.temperature_c);
      return;
    }
    case PGN_SWITCH_BANK: {
      mark_bms_seen(src);
      SwitchBank sb;
      if (!decode_switch_bank(data, sb)) return;
      if (contactor_) contactor_->publish_state(sb.contactor);
      if (alarm_) alarm_->publish_state(sb.alarm);
      if (low_voltage_) low_voltage_->publish_state(sb.low_voltage);
      if (high_voltage_) high_voltage_->publish_state(sb.high_voltage);
      return;
    }
    case PGN_DC_STATUS: {
      mark_bms_seen(src);
      std::vector<uint8_t> payload;
      if (!fast_packets_.add((pgn << 8) | src, data, payload)) return;
      DcDetailedStatus dc;
      if (!decode_dc_detailed_status(payload, dc)) return;
      if (soc_ && !std::isnan(dc.soc)) soc_->publish_state(dc.soc);
      if (time_to_go_ && !std::isnan(dc.time_remaining_min)) time_to_go_->publish_state(dc.time_remaining_min);
      return;
    }
    case PGN_PRODUCT_INFO: {
      if (bms_src_addr_ == VECAN_BROADCAST) return;  // only once the BMS is known
      std::vector<uint8_t> payload;
      if (fast_packets_.add((pgn << 8) | src, data, payload)) parse_product_info(payload);
      return;
    }
    case PGN_VREG:
      if (dest == own_addr_ || dest == VECAN_BROADCAST) parse_vreg_response(src, data);
      return;
    case PGN_VREG_FP: {
      if (dest != own_addr_ && dest != VECAN_BROADCAST) return;
      std::vector<uint8_t> payload;
      if (fast_packets_.add((pgn << 8) | src, data, payload)) parse_vreg_response(src, payload);
      return;
    }
    default:
      return;
  }
}

// ---------------------------------------------------------------------------
// VREG responses
// ---------------------------------------------------------------------------

void VictronVecan::parse_vreg_response(uint8_t src, const std::vector<uint8_t> &d) {
  if (d.size() < 6) return;
  if (d[0] != VREG_MFR_LOW || d[1] != VREG_MFR_HIGH) return;

  const uint16_t vreg = le16(d, 2);

  // Requests (our own or another node's) carry regId 0x0001 — not a value.
  if (vreg == VREG_CMD_REQUEST) return;
  if (bms_src_addr_ == VECAN_BROADCAST || src != bms_src_addr_) return;

  for (auto &listener : vreg_listeners_) listener(vreg, d);

  // NACK: bytes 4-5 = register, bytes 6-7 = error code
  if (vreg == VREG_CMD_ACK) {
    if (d.size() < 8) return;
    uint16_t nack_reg = le16(d, 4);
    uint16_t code = le16(d, 6);
    ESP_LOGD(TAG, "VREG 0x%04X rejected by 0x%02X, code 0x%04X", nack_reg, src, code);
    // High byte 0x80 = "VREGs not supported" (low byte may carry extra info)
    if ((code & 0xFF00) == VREG_ERR_NOT_SUPPORTED) drop_unsupported_vreg(nack_reg);
    return;
  }

  vreg_rx_.record(vreg, millis());

  switch (vreg) {
    case VREG_SOC: {
      float v = decode_vreg_value(d, VREG_UN16);
      if (soc_vreg_ && !std::isnan(v)) soc_vreg_->publish_state(v * 0.01f);
      break;
    }
    case VREG_TIME_TO_GO: {
      float v = decode_vreg_value(d, VREG_UN16);
      if (ttg_vreg_ && !std::isnan(v)) ttg_vreg_->publish_state(v);
      break;
    }
    case VREG_MIN_MAX_CELL_V: {
      float vmin = decode_vreg_value(d, VREG_UN16, 0);
      float vmax = decode_vreg_value(d, VREG_UN16, 2);
      if (min_cell_v_ && !std::isnan(vmin)) min_cell_v_->publish_state(vmin * 0.01f);
      if (max_cell_v_ && !std::isnan(vmax)) max_cell_v_->publish_state(vmax * 0.01f);
      break;
    }
    case VREG_HIST_CUMULATIVE_AH: {
      float v = decode_vreg_value(d, VREG_SN32);
      if (cumulative_ah_ && !std::isnan(v)) cumulative_ah_->publish_state(v * 0.1f);
      break;
    }
    case VREG_HIST_MIN_VOLTAGE: {
      float v = decode_vreg_value(d, VREG_SN32);
      if (hist_min_voltage_ && !std::isnan(v)) hist_min_voltage_->publish_state(v * 0.01f);
      break;
    }
    case VREG_BMS_FLAGS: {
      if (d.size() < 8) break;
      uint32_t flags = le32(d, 4);
      ESP_LOGD(TAG, "BMS flags: 0x%08X", (unsigned) flags);
      if (allow_charge_) allow_charge_->publish_state((flags & BMS_FLAG_ALLOWED_TO_CHARGE) != 0);
      if (allow_discharge_) allow_discharge_->publish_state((flags & BMS_FLAG_ALLOWED_TO_DISCHARGE) != 0);
      break;
    }
    case VREG_MODEL_NAME: {
      // string32, ASCIIZ (fast packet)
      std::string name = n2k_string(d, 4, d.size() - 4);
      if (!name.empty()) publish_product_name(name, "VREG 0x010B");
      break;
    }
    case VREG_DEVICE_STATE:
      ESP_LOGD(TAG, "BMS device state: 0x%02X", d[4]);
      break;
    default:
      break;
  }
}

// ---------------------------------------------------------------------------
// ISO acknowledgement (PGN 59392): byte 0 = control (0 ACK, 1 NACK, 2 access
// denied, 3 cannot respond), bytes 5-7 = PGN the acknowledgement refers to.
// ---------------------------------------------------------------------------

void VictronVecan::parse_iso_ack(uint8_t src, const std::vector<uint8_t> &d) {
  if (d.size() < 8) return;
  uint32_t pgn = (uint32_t) d[5] | ((uint32_t) d[6] << 8) | ((uint32_t) d[7] << 16);
  static const char *const CONTROL[] = {"ACK", "NACK", "access denied", "cannot respond"};
  const char *control = d[0] < 4 ? CONTROL[d[0]] : "unknown";
  if (pgn == PGN_PRODUCT_INFO && d[0] != 0) {
    ESP_LOGW(TAG, "0x%02X answered the product info request with %s", src, control);
  } else {
    ESP_LOGD(TAG, "ISO acknowledgement from 0x%02X for PGN %u: %s", src, (unsigned) pgn, control);
  }
}

// ---------------------------------------------------------------------------
// Product name: PGN 126996 (fast packet, 134 bytes, canboat field order)
// Byte 0-1 NMEA 2000 version, 2-3 product code, 4-35 model ID, 36-67 software
// version, 68-99 model version, 100-131 serial code, 132 cert level, 133 LEN
// ---------------------------------------------------------------------------

void VictronVecan::parse_product_info(const std::vector<uint8_t> &d) {
  std::string name = n2k_string(d, 4, 32);
  if (name.empty()) return;
  ESP_LOGI(TAG, "BMS software %s, serial %s", n2k_string(d, 36, 32).c_str(), n2k_string(d, 100, 32).c_str());
  publish_product_name(name, "PGN 126996");
}

void VictronVecan::publish_product_name(const std::string &name, const char *source) {
  if (!product_info_received_) ESP_LOGI(TAG, "BMS product: %s (%s)", name.c_str(), source);
  product_info_received_ = true;
  remove_poll_register(VREG_MODEL_NAME);  // static, no need to poll it again
  if (product_name_) product_name_->publish_state(name);
}

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------

void VictronVecan::dump_config() {
  ESP_LOGCONFIG(TAG, "Victron VE.CAN:");
  ESP_LOGCONFIG(TAG, "  Own CAN address: 0x%02X (preferred 0x%02X)", own_addr_, preferred_addr_);
  if (fixed_bms_addr_) {
    ESP_LOGCONFIG(TAG, "  BMS address: 0x%02X (fixed)", bms_src_addr_);
  } else {
    ESP_LOGCONFIG(TAG, "  BMS address: auto-discovery");
  }
  ESP_LOGCONFIG(TAG, "  VREG poll interval: %u ms, %u registers", (unsigned) get_update_interval(),
                (unsigned) vreg_poll_list_.size());
  ESP_LOGCONFIG(TAG, "  BMS timeout: %u ms", (unsigned) bms_timeout_ms_);  LOG_SENSOR("  ", "Voltage", voltage_);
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
