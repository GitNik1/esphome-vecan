#include "victron_vecan.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/core/macros.h"
#include "esphome/core/version.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace esphome {
namespace victron_vecan {

static const char *const TAG = "victron_vecan";

void publish_or_unknown(sensor::Sensor *s, float value) {
  if (s == nullptr) return;
  if (std::isnan(value) && (!s->has_state() || std::isnan(s->state))) return;
  s->publish_state(value);
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------

void VictronVecan::setup() {
  // Only poll registers that feed a configured sensor
  vreg_poll_list_.clear();
  if (soc_vreg_) vreg_poll_list_.push_back(VREG_SOC);
  if (ttg_vreg_) vreg_poll_list_.push_back(VREG_TIME_TO_GO);
  if (cumulative_ah_) vreg_poll_list_.push_back(VREG_HIST_CUMULATIVE_AH);
  if (hist_min_voltage_) vreg_poll_list_.push_back(VREG_HIST_MIN_VOLTAGE);
  if (allow_charge_ || allow_discharge_) vreg_poll_list_.push_back(VREG_BMS_FLAGS);
  if (product_name_) {
    vreg_poll_list_.push_back(VREG_MODEL_NAME);
    single_registers_.push_back(VREG_MODEL_NAME);  // string: no group request
  }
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
#if ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 12, 0)
  canbus_->add_frame_callback([this](const canbus::CanFrame &frame) {
    if (!frame.use_extended_id)
      return;
    this->on_frame(frame.can_id, frame.remote_transmission_request,
                   std::vector<uint8_t>(frame.data, frame.data + frame.payload_length()));
  });
#else
  // add_frame_callback() does not exist yet, add_callback() is removed in ESPHome 2027.5
  canbus_->add_callback([this](uint32_t can_id, bool extended_id, bool rtr, const std::vector<uint8_t> &data) {
    if (!extended_id)
      return;
    this->on_frame(can_id, rtr, data);
  });
#endif
}

// ---------------------------------------------------------------------------
// Periodic work
// ---------------------------------------------------------------------------

void VictronVecan::update() {
  // Start a new cycle: every register in the list is requested once (alone or as
  // part of a group), spaced by VREG_TX_SPACING_MS (sent from loop()).
  if (vreg_poll_list_.empty()) return;
  if (poll_active_) {
    // Restarting here would never reach the registers at the end of the queue
    if (!poll_overrun_logged_ && !tx_failed_ && can_transmit()) {
      poll_overrun_logged_ = true;
      ESP_LOGW(TAG, "%u VREG requests take longer than vreg_poll_interval (%u ms), registers are polled less often",
               (unsigned) poll_queue_.size(), (unsigned) get_update_interval());
    }
    return;
  }
  build_poll_queue(millis());
  poll_next_ = 0;
  poll_active_ = !poll_queue_.empty();
}

void VictronVecan::rebuild_poll_groups() {
  groups_dirty_ = false;
  // Keep the request state of groups that survive the re-plan (same block and members),
  // so dropping a register elsewhere does not reset their silence counting.
  std::vector<PollGroup> old;
  old.swap(poll_groups_);
  std::vector<VregGroupPlan> plan;
  std::vector<uint16_t> groupable;
  std::vector<uint16_t> singles;
  for (uint16_t reg : vreg_poll_list_) {
    bool single = !group_requests_ ||
                  std::find(single_registers_.begin(), single_registers_.end(), reg) != single_registers_.end();
    (single ? singles : groupable).push_back(reg);
  }
  if (!groupable.empty()) plan = plan_vreg_groups(groupable);
  for (uint16_t reg : singles) {
    VregGroupPlan single;
    single.base = reg;
    single.members = {reg};
    plan.push_back(single);
  }
  for (auto &p : plan) {
    PollGroup g;
    g.plan = p;
    uint32_t key = ((uint32_t) p.base << 16) | p.mask;
    g.disabled = std::find(disabled_groups_.begin(), disabled_groups_.end(), key) != disabled_groups_.end();
    bool kept = false;
    for (const auto &o : old) {
      if (o.plan.base == p.base && o.plan.mask == p.mask && o.plan.members == p.members) {
        g.last_request_ms = o.last_request_ms;
        g.requested = o.requested;
        g.silent = o.silent;
        kept = true;
        break;
      }
    }
    if (p.mask != 0xFFFF && !g.disabled && !kept)
      ESP_LOGD(TAG, "Group request 0x%04X/0x%04X for %u registers", p.base, p.mask, (unsigned) p.members.size());
    poll_groups_.push_back(g);
  }
}

void VictronVecan::disable_poll_group(PollGroup &g, const char *reason) {
  if (g.disabled) return;
  g.disabled = true;
  disabled_groups_.push_back(((uint32_t) g.plan.base << 16) | g.plan.mask);
  ESP_LOGW(TAG, "Group request 0x%04X/0x%04X %s, using single requests", g.plan.base, g.plan.mask, reason);
}

void VictronVecan::build_poll_queue(uint32_t now) {
  if (groups_dirty_) rebuild_poll_groups();
  poll_queue_.clear();
  const uint32_t fresh_window = get_update_interval() / 2;

  for (size_t i = 0; i < poll_groups_.size(); i++) {
    PollGroup &g = poll_groups_[i];
    auto push_single = [this](uint16_t reg) { poll_queue_.push_back({reg, 0xFFFF, -1}); };
    bool was_requested = g.requested;
    g.requested = false;

    if (g.plan.mask == 0xFFFF || g.disabled) {
      for (uint16_t reg : g.plan.members) push_single(reg);
      continue;
    }

    // Did the device answer the previous group request at all?
    if (was_requested && bms_online_) {
      bool any = false;
      for (uint16_t reg : g.plan.members) any |= vreg_rx_.received_since(reg, g.last_request_ms, now);
      if (any) {
        g.silent = 0;
      } else if (++g.silent >= 2) {
        disable_poll_group(g, "got no answer twice");
        for (uint16_t reg : g.plan.members) push_single(reg);
        continue;
      }
    }

    std::vector<uint16_t> stale;
    for (uint16_t reg : g.plan.members) {
      if (!vreg_rx_.is_fresh(reg, now, fresh_window)) stale.push_back(reg);
    }
    if (stale.empty()) continue;
    if (stale.size() == 1) {
      push_single(stale[0]);
      continue;
    }
    poll_queue_.push_back({g.plan.base, g.plan.mask, (int16_t) i});
    // Members missing from the last group answer (unsupported or a lost frame) are also
    // requested alone; an unsupported one is then NACKed and dropped.
    if (was_requested && g.silent == 0) {
      for (uint16_t reg : stale) {
        if (!vreg_rx_.received_since(reg, g.last_request_ms, now)) push_single(reg);
      }
    }
  }
}

bool VictronVecan::handle_group_nack(uint16_t reg, uint16_t code) {
  if (code < 0x8000) return false;
  const uint32_t now = millis();
  for (auto &g : poll_groups_) {
    if (g.plan.mask == 0xFFFF || g.disabled || g.plan.base != reg || !g.requested) continue;
    if (now - g.last_request_ms > 2000) continue;
    disable_poll_group(g, "was rejected");
    return true;
  }
  return false;
}

void VictronVecan::loop() {
  const uint32_t now = millis();
  // After a failed transmission (bus off, nobody acknowledges) try again only once per second
  const bool tx_slot = now - last_tx_ms_ >= (tx_failed_ ? TX_RETRY_MS : VREG_TX_SPACING_MS);

  if (!product_info_tx_.empty() && can_transmit() && !claim_pending_) {
    // Own product information (answer to an ISO request): one fast-packet frame per
    // loop, without the request spacing, so the packet is not torn apart.
    if (send_frame(PGN_PRODUCT_INFO, 6, VECAN_BROADCAST, product_info_tx_.front())) {
      product_info_tx_.erase(product_info_tx_.begin());
    } else {
      product_info_tx_.clear();  // incomplete packets are useless, the other node asks again
    }
  } else if (!vreg_fp_tx_.empty() && can_transmit() && !claim_pending_ && bms_src_addr_ != VECAN_BROADCAST) {
    // String write: one fast-packet frame per loop, like the product information
    if (send_frame(PGN_VREG_FP, 7, bms_src_addr_, vreg_fp_tx_.front())) {
      vreg_fp_tx_.erase(vreg_fp_tx_.begin());
    } else {
      ESP_LOGW(TAG, "String write to the BMS failed, not written");
      vreg_fp_tx_.clear();
    }
  } else if (claim_pending_ && tx_slot) {
    send_address_claim();
  } else if (tx_slot && can_transmit() && send_bit_write_request(now)) {
    // Bit field write: the register was requested, the answer triggers the write
  } else if (poll_active_ && tx_slot && can_transmit()) {
    // Skip single registers the BMS has sent on its own within half a poll interval
    const uint32_t fresh_window = get_update_interval() / 2;
    while (poll_next_ < poll_queue_.size() && poll_queue_[poll_next_].mask == 0xFFFF &&
           vreg_rx_.is_fresh(poll_queue_[poll_next_].reg, now, fresh_window)) {
      ESP_LOGV(TAG, "VREG 0x%04X recently broadcast, not polled", poll_queue_[poll_next_].reg);
      poll_next_++;
    }
    if (poll_next_ < poll_queue_.size()) {
      const PollRequest &req = poll_queue_[poll_next_];
      // If we've seen a frame from the BMS, target it directly; else broadcast.
      // A request that could not be sent is repeated.
      if (send_frame(PGN_VREG, 7, bms_src_addr_, vreg_request_frame(req.reg, req.mask))) {
        if (req.group >= 0 && (size_t) req.group < poll_groups_.size()) {
          poll_groups_[req.group].requested = true;
          poll_groups_[req.group].last_request_ms = now;
        }
        poll_next_++;
      }
    }
    if (poll_next_ >= poll_queue_.size()) poll_active_ = false;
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
  check_bit_write_timeouts(now);
  check_expired_vregs(now);
}

void VictronVecan::check_expired_vregs(uint32_t now) {
  if (vreg_timeout_ms_ == 0 || !bms_online_ || now - last_expiry_check_ms_ < 1000) return;
  last_expiry_check_ms_ = now;
  for (uint16_t reg : vreg_rx_.take_expired(now, vreg_timeout_ms_)) {
    if (std::find(static_registers_.begin(), static_registers_.end(), reg) != static_registers_.end()) continue;
    bool used = false;
    auto expire = [&used](sensor::Sensor *s) {
      if (s == nullptr) return;
      used = true;
      s->publish_state(NAN);
    };
    if (reg == VREG_SOC) expire(soc_vreg_);
    if (reg == VREG_TIME_TO_GO) expire(ttg_vreg_);
    if (reg == VREG_HIST_CUMULATIVE_AH) expire(cumulative_ah_);
    if (reg == VREG_HIST_MIN_VOLTAGE) expire(hist_min_voltage_);
    if (reg == VREG_BMS_FLAGS) {
      for (auto *b : {allow_charge_, allow_discharge_}) {
        if (b == nullptr) continue;
        used = true;
        b->invalidate_state();
      }
    }
    for (auto &l : expired_listeners_) {
      if (l.reg != reg) continue;
      used = true;
      l.callback();
    }
    if (used)
      ESP_LOGW(TAG, "VREG 0x%04X not received for %u ms, value set to unknown", reg, (unsigned) vreg_timeout_ms_);
  }
}

bool VictronVecan::send_frame(uint32_t pgn, uint8_t priority, uint8_t dest, const std::vector<uint8_t> &data) {
  uint32_t can_id = make_can_id(priority, pgn, dest, own_addr_);
  const canbus::Error err = canbus_->send_data(can_id, true, data);
  last_tx_ms_ = millis();
  const bool failed = err != canbus::ERROR_OK;
  // Logged on changes only, a disconnected bus would fill the log
  if (failed && !tx_failed_) ESP_LOGW(TAG, "CAN transmission failed (error %u)", (unsigned) err);
  if (!failed && tx_failed_) ESP_LOGI(TAG, "CAN transmission works again");
  tx_failed_ = failed;
  return !failed;
}

// ---------------------------------------------------------------------------
// ISO address claim (PGN 60928)
// ---------------------------------------------------------------------------

void VictronVecan::send_address_claim() {
  // From the null address the same frame means "cannot claim"; after it we stay silent
  if (own_addr_ != VECAN_NULL_ADDR) ESP_LOGD(TAG, "Claiming CAN address 0x%02X", own_addr_);
  if (!send_frame(PGN_ADDRESS_CLAIM, 6, VECAN_BROADCAST, iso_name_frame(iso_name_))) return;  // stays pending
  claim_pending_ = false;
  if (own_addr_ != VECAN_NULL_ADDR) claim_sent_ = true;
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

void VictronVecan::handle_iso_request(uint8_t src, uint8_t dest, const std::vector<uint8_t> &d) {
  if (dest != VECAN_BROADCAST && dest != own_addr_) return;
  const uint32_t pgn = iso_requested_pgn(d);
  if (pgn == PGN_ADDRESS_CLAIM) {
    claim_pending_ = true;
  } else if (pgn == PGN_PRODUCT_INFO && product_info_tx_.empty()) {
    // Answer with our own product information, so a GX lists this node with a name
    ESP_LOGD(TAG, "Product information requested by 0x%02X", src);
    uint8_t raw[6];
    get_mac_address_raw(raw);
    char mac[13];
    snprintf(mac, sizeof(mac), "%02X%02X%02X%02X%02X%02X", raw[0], raw[1], raw[2], raw[3], raw[4], raw[5]);
    auto payload = product_info_payload(PRODUCT_INFO_N2K_VERSION, PRODUCT_INFO_CODE, PRODUCT_INFO_MODEL,
                                        ESPHOME_VERSION, App.get_name(), mac, 0, 1);
    product_info_tx_ = fast_packet_frames(payload, product_info_seq_);
    product_info_seq_ = (product_info_seq_ + 1) & 0x07;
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
    ESP_LOGI(TAG, "BMS 0x%02X online", bms_src_addr_);
  }
}

void VictronVecan::set_bms_offline() {
  bms_online_ = false;
  if (!fixed_bms_addr_) bms_src_addr_ = VECAN_BROADCAST;  // re-discover, the BMS may come back elsewhere
  fast_packets_.clear();
  vreg_rx_.clear();
  if (!bit_writes_.empty()) ESP_LOGW(TAG, "BMS offline, %u pending bit writes dropped", (unsigned) bit_writes_.size());
  vreg_fp_tx_.clear();  // the rest of a string write must not go to a device found later
  bit_writes_.clear();  // the settings may be different when the BMS comes back
  for (auto &g : poll_groups_) {
    g.requested = false;
    g.silent = 0;
  }
  product_info_received_ = false;  // ask again after reconnect (could be another device)
  last_iso_request_ms_ = 0;
  if (product_name_) add_poll_register(VREG_MODEL_NAME, true);
  ESP_LOGW(TAG, "No frames from the BMS for %u ms, values set to unknown", (unsigned) bms_timeout_ms_);

  for (auto *s : {voltage_, current_, temperature_, soc_, time_to_go_, soc_vreg_, ttg_vreg_,
                  cumulative_ah_, hist_min_voltage_}) {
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

void VictronVecan::add_poll_register(uint16_t vreg_id, bool single) {
  static_registers_.erase(std::remove(static_registers_.begin(), static_registers_.end(), vreg_id),
                          static_registers_.end());
  if (single && std::find(single_registers_.begin(), single_registers_.end(), vreg_id) == single_registers_.end()) {
    single_registers_.push_back(vreg_id);
    groups_dirty_ = true;
  }
  if (std::find(extra_poll_registers_.begin(), extra_poll_registers_.end(), vreg_id) == extra_poll_registers_.end())
    extra_poll_registers_.push_back(vreg_id);
  // Platforms set up after the hub: add directly to the active list
  if (setup_done_ &&
      std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), vreg_id) == vreg_poll_list_.end()) {
    vreg_poll_list_.push_back(vreg_id);
    groups_dirty_ = true;
  }
}

void VictronVecan::stop_polling(uint16_t vreg_id) {
  if (std::find(static_registers_.begin(), static_registers_.end(), vreg_id) == static_registers_.end())
    static_registers_.push_back(vreg_id);
  remove_poll_register(vreg_id);
}

void VictronVecan::remove_poll_register(uint16_t vreg_id) {
  auto it = std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), vreg_id);
  if (it == vreg_poll_list_.end()) return;
  vreg_poll_list_.erase(it);
  groups_dirty_ = true;  // a running cycle keeps its queue, the next one is planned anew
}

void VictronVecan::drop_unsupported_vreg(uint16_t vreg_id) {
  if (std::find(vreg_poll_list_.begin(), vreg_poll_list_.end(), vreg_id) == vreg_poll_list_.end()) return;
  remove_poll_register(vreg_id);
  ESP_LOGW(TAG, "BMS does not support VREG 0x%04X, polling for it stopped", vreg_id);
}

bool VictronVecan::check_writable(uint16_t vreg_id) {
  // Commands must be addressed to a specific node (VE.Can-registers-public.pdf, "Changing a value").
  // Auto-discovery takes the first node that sends battery PGNs, which is good enough for reading
  // only: with a second battery, shunt or GX on the bus the write could reach the wrong device.
  if (!fixed_bms_addr_) {
    ESP_LOGW(TAG, "Cannot write VREG 0x%04X: set 'bms_address' in the configuration", vreg_id);
    return false;
  }
  if (!can_transmit()) {
    ESP_LOGW(TAG, "Cannot write VREG 0x%04X: no own CAN address", vreg_id);
    return false;
  }
  return true;
}

bool VictronVecan::write_vreg(uint16_t vreg_id, uint32_t value, uint8_t len) {
  if (!check_writable(vreg_id)) return false;
  ESP_LOGD(TAG, "VREG write 0x%04X = 0x%X -> 0x%02X", vreg_id, (unsigned) value, bms_src_addr_);
  return send_frame(PGN_VREG, 7, bms_src_addr_, vreg_write_frame(vreg_id, value, len));
}

bool VictronVecan::write_vreg_bits(uint16_t vreg_id, uint32_t mask, bool on) {
  if (!check_writable(vreg_id)) return false;
  for (auto &w : bit_writes_) {
    if (w.reg != vreg_id) continue;
    w.mask |= mask;
    w.bits = set_bits(w.bits, mask, on);
    return true;
  }
  bit_writes_.push_back({vreg_id, mask, on ? mask : 0, BIT_QUEUED, 0, 0});
  return true;
}

bool VictronVecan::send_bit_write_request(uint32_t now) {
  if (bms_src_addr_ == VECAN_BROADCAST) return false;
  auto it = std::find_if(bit_writes_.begin(), bit_writes_.end(),
                         [](const BitWrite &w) { return w.state == BIT_QUEUED; });
  if (it == bit_writes_.end()) return false;
  it->reads++;
  it->since = now;
  if (send_frame(PGN_VREG, 7, bms_src_addr_, vreg_request_frame(it->reg))) {
    it->state = BIT_READING;
  } else if (it->reads >= BIT_WRITE_READ_TRIES) {
    ESP_LOGW(TAG, "VREG 0x%04X: not written, CAN transmission failed", it->reg);
    bit_writes_.erase(it);
  }
  return true;
}

void VictronVecan::handle_bit_write_report(uint16_t reg, const std::vector<uint8_t> &d) {
  auto it = std::find_if(bit_writes_.begin(), bit_writes_.end(), [reg](const BitWrite &w) { return w.reg == reg; });
  if (it == bit_writes_.end() || it->state == BIT_QUEUED || d.size() < 8) return;
  if (it->state == BIT_READING) {
    const uint32_t current = le32(d, 4);
    const uint32_t value = (current & ~it->mask) | (it->bits & it->mask);
    it->mask = it->bits = 0;
    if (value != current && write_vreg(reg, value, 4)) {
      it->state = BIT_WRITING;
      it->since = millis();
      return;
    }
  }
  // Written (or nothing to change): bits requested meanwhile start with a new read
  if (it->mask == 0) {
    bit_writes_.erase(it);
  } else {
    it->state = BIT_QUEUED;
    it->reads = 0;
  }
}

void VictronVecan::check_bit_write_timeouts(uint32_t now) {
  for (auto it = bit_writes_.begin(); it != bit_writes_.end();) {
    // signed: a write sent during this loop() may be newer than `now`
    if (it->state == BIT_QUEUED || (int32_t) (now - it->since) < (int32_t) BIT_WRITE_TIMEOUT_MS) {
      ++it;
      continue;
    }
    if (it->state == BIT_READING && it->reads < BIT_WRITE_READ_TRIES) {
      it->state = BIT_QUEUED;
    } else if (it->state == BIT_WRITING && it->mask != 0) {
      ESP_LOGW(TAG, "VREG 0x%04X: write not confirmed by the BMS", it->reg);
      it->state = BIT_QUEUED;
      it->reads = 0;
    } else {
      ESP_LOGW(TAG, "VREG 0x%04X: %s", it->reg,
               it->state == BIT_READING ? "not written, the BMS does not report its value"
                                        : "write not confirmed by the BMS");
      it = bit_writes_.erase(it);
      continue;
    }
    ++it;
  }
}

void VictronVecan::handle_bit_write_nack(uint16_t reg) {
  auto it = std::find_if(bit_writes_.begin(), bit_writes_.end(), [reg](const BitWrite &w) { return w.reg == reg; });
  if (it == bit_writes_.end() || it->state == BIT_QUEUED) return;
  if (it->state == BIT_WRITING && it->mask != 0) {
    // Bits requested after the rejected write are still to be written
    it->state = BIT_QUEUED;
    it->reads = 0;
  } else {
    bit_writes_.erase(it);
  }
}

bool VictronVecan::write_vreg_string(uint16_t vreg_id, const std::string &value) {
  if (!check_writable(vreg_id)) return false;
  ESP_LOGD(TAG, "VREG write 0x%04X = \"%s\" -> 0x%02X", vreg_id, value.c_str(), bms_src_addr_);
  if (vreg_string_fits_single_frame(value)) {
    return send_frame(PGN_VREG, 7, bms_src_addr_, vreg_string_single_frame(vreg_id, value));
  } else {
    if (!vreg_fp_tx_.empty()) {
      ESP_LOGW(TAG, "Cannot write VREG 0x%04X: previous string write still being sent", vreg_id);
      return false;
    }
    vreg_fp_tx_ = fast_packet_frames(vreg_string_payload(vreg_id, value), vreg_fp_seq_);
    vreg_fp_seq_ = (vreg_fp_seq_ + 1) & 0x07;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Incoming frame dispatcher
// ---------------------------------------------------------------------------

// One log line per frame: "29>FF 61184 1CEFFF29 66 99 FF 0F 8C 19 00 00 | VREG 0x0FFF: 8C 19 00 00".
// Fast-packet VREGs (PGN 126720) of any node are reassembled and logged once more decoded.
void VictronVecan::dump_frame(uint32_t can_id, uint32_t pgn, uint8_t src, uint8_t dest,
                              const std::vector<uint8_t> &data) {
  static const char *const FRAME_TAG = "victron_vecan.frame";
  char hex[3 * 8 + 1];
  size_t n = 0;
  for (size_t i = 0; i < data.size() && i < 8; i++) n += snprintf(hex + n, sizeof(hex) - n, "%02X ", data[i]);
  if (n > 0) hex[n - 1] = '\0';
  else hex[0] = '\0';
  std::string text = pgn == PGN_VREG ? vreg_frame_text(data) : "";
  ESP_LOGI(FRAME_TAG, "%02X>%02X %u %08X %s%s%s", src, dest, (unsigned) pgn, (unsigned) can_id, hex,
           text.empty() ? "" : " | ", text.c_str());
  if (pgn == PGN_VREG_FP) {
    std::vector<uint8_t> payload;
    if (dump_fast_packets_.add((pgn << 8) | src, data, payload)) {
      text = vreg_frame_text(payload);
      ESP_LOGI(FRAME_TAG, "%02X>%02X %u fast packet %u bytes | %s", src, dest, (unsigned) pgn,
               (unsigned) payload.size(), text.c_str());
    }
  }
}

void VictronVecan::on_frame(uint32_t can_id, bool rtr, const std::vector<uint8_t> &data) {
  if (rtr || data.empty()) return;

  const uint32_t pgn = pgn_from_can_id(can_id);
  const uint8_t src = src_from_can_id(can_id);
  const uint8_t dest = dest_from_can_id(can_id);

  if (dump_frames_) dump_frame(can_id, pgn, src, dest, data);

  switch (pgn) {
    case PGN_ADDRESS_CLAIM:
      handle_address_claim(src, data);
      return;
    case PGN_ISO_REQUEST:
      handle_iso_request(src, dest, data);
      return;
    case PGN_ISO_ACK:
      if (dest == own_addr_ || dest == VECAN_BROADCAST) parse_iso_ack(src, data);
      return;
    default:
      break;
  }

  // VE.Can-registers-public.pdf, "Minimum requirement": a destination specific request or
  // command from any node (e.g. a GX) is answered at least with NACK 0x8000 (no VREG support).
  // Broadcast requests get no NACK.
  uint16_t reg;
  if (pgn == PGN_VREG && dest == own_addr_ && can_transmit() && vreg_needs_nack(data, reg)) {
    ESP_LOGD(TAG, "VREG 0x%04X requested by 0x%02X: not supported (NACK)", reg, src);
    send_frame(PGN_VREG, 7, src, vreg_ack_frame(reg, VREG_ERR_NOT_SUPPORTED));
  }

  // Everything below is BMS data: ignore other nodes (other batteries, shunts, ...)
  if (!accept_bms_frame(src)) return;

  switch (pgn) {
    case PGN_BATTERY_STATUS: {
      mark_bms_seen(src);
      BatteryStatus bs;
      if (!decode_battery_status(data, bs)) return;
      publish_or_unknown(voltage_, bs.voltage);
      publish_or_unknown(current_, bs.current);
      publish_or_unknown(temperature_, bs.temperature_c);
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
      publish_or_unknown(soc_, dc.soc);
      publish_or_unknown(time_to_go_, dc.time_remaining_min);
      return;
    }
    case PGN_PRODUCT_INFO: {
      if (bms_src_addr_ == VECAN_BROADCAST) return;  // only once the BMS is known
      std::vector<uint8_t> payload;
      if (fast_packets_.add((pgn << 8) | src, data, payload)) parse_product_info(payload);
      return;
    }
    case PGN_VREG: {
      if (dest == own_addr_ || dest == VECAN_BROADCAST) parse_vreg_response(src, data);
      return;
    }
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
  if (!vreg_has_header(d)) return;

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
    if (code >= 0x8000) handle_bit_write_nack(nack_reg);
    ESP_LOGD(TAG, "VACK for VREG 0x%04X from 0x%02X: 0x%04X (%s)", nack_reg, src, code, vack_code_text(code));
    // A NACK for a group request names the group's base register: split the group
    // instead of dropping that register.
    if (handle_group_nack(nack_reg, code)) return;
    // Only high byte 0x80 (VREG not supported) stops polling. Other codes may answer
    // a write: a Lynx Smart BMS answers a write to 0x010E with 0x8102 while it
    // still reads the register fine.
    if ((code & 0xFF00) == VREG_ERR_NOT_SUPPORTED) drop_unsupported_vreg(nack_reg);
    return;
  }

  vreg_rx_.record(vreg, millis());
  handle_bit_write_report(vreg, d);

  switch (vreg) {
    case VREG_SOC: {
      float v = decode_vreg_value(d, VREG_UN16);
      publish_or_unknown(soc_vreg_, v * 0.01f);
      break;
    }
    case VREG_TIME_TO_GO: {
      float v = decode_vreg_value(d, VREG_UN16);
      publish_or_unknown(ttg_vreg_, v);
      break;
    }
    case VREG_HIST_CUMULATIVE_AH: {
      float v = decode_vreg_value(d, VREG_SN32);
      publish_or_unknown(cumulative_ah_, v * 0.1f);
      break;
    }
    case VREG_HIST_MIN_VOLTAGE: {
      float v = decode_vreg_value(d, VREG_SN32);
      publish_or_unknown(hist_min_voltage_, v * 0.01f);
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
      if (d.size() < 5) break;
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
  ESP_LOGCONFIG(TAG, "  VREG poll interval: %u ms, %u registers, group requests: %s, frame dump: %s",
                (unsigned) get_update_interval(), (unsigned) vreg_poll_list_.size(), YESNO(group_requests_),
                YESNO(dump_frames_));
  ESP_LOGCONFIG(TAG, "  BMS timeout: %u ms", (unsigned) bms_timeout_ms_);
  ESP_LOGCONFIG(TAG, "  VREG timeout: %u ms", (unsigned) vreg_timeout_ms_);
  LOG_SENSOR("  ", "Voltage", voltage_);
  LOG_SENSOR("  ", "Current", current_);
  LOG_SENSOR("  ", "Temperature", temperature_);
  LOG_SENSOR("  ", "SoC (PGN)", soc_);
  LOG_SENSOR("  ", "Time to Go (PGN)", time_to_go_);
  LOG_SENSOR("  ", "SoC (VREG)", soc_vreg_);
  LOG_SENSOR("  ", "Time to Go (VREG)", ttg_vreg_);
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
