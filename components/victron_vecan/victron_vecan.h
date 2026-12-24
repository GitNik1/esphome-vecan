#pragma once

#include "esphome/core/component.h"
#include "esphome/components/canbus/canbus.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"

#include "vecan_codec.h"

#include <functional>
#include <string>
#include <vector>

namespace esphome {
namespace victron_vecan {

// NMEA2000 PGNs broadcast by Lynx Smart BMS
static const uint32_t PGN_PRODUCT_INFO    = 126996;
static const uint32_t PGN_SWITCH_BANK     = 127501;
static const uint32_t PGN_DC_STATUS       = 127506;
static const uint32_t PGN_BATTERY_STATUS  = 127508;

// Victron VREGs: single frame 0xEF00 (61184), fast packet 0x1EF00 (126720)
static const uint32_t PGN_VREG    = 61184;
static const uint32_t PGN_VREG_FP = 126720;

// ISO 11783 / NMEA2000 network management
static const uint32_t PGN_ISO_REQUEST   = 59904;  // request a PGN
static const uint32_t PGN_ISO_ACK       = 59392;  // acknowledgement
static const uint32_t PGN_ADDRESS_CLAIM = 60928;  // address claim (NAME)
static const uint32_t ISO_REQUEST_RETRY_MS = 30000;

// Own product information (PGN 126996), sent when another node requests it
static const char *const PRODUCT_INFO_MODEL = "ESPHome victron_vecan";
static const uint16_t PRODUCT_INFO_N2K_VERSION = 2100;  // NMEA 2000 v2.100
static const uint16_t PRODUCT_INFO_CODE = 1;

// ISO NAME of this node: hobby/unassigned manufacturer code, marine industry group,
// device class 120 / function 130 ("display"), as Victron's own GX main interface uses.
static const uint16_t NAME_MANUFACTURER = 2046;
static const uint8_t NAME_INDUSTRY_GROUP = 4;
static const uint8_t NAME_DEVICE_CLASS = 120;
static const uint8_t NAME_FUNCTION = 130;

static const uint8_t VECAN_BROADCAST = 0xFF;
static const uint8_t VECAN_NULL_ADDR = 0xFE;  // "cannot claim"

// Minimum gap between two transmitted frames of this component
static const uint32_t VREG_TX_SPACING_MS = 50;
// ... and after a failed transmission
static const uint32_t TX_RETRY_MS = 1000;

// Bit field writes (write_vreg_bits): wait this long for the BMS' answer, read this often
static const uint32_t BIT_WRITE_TIMEOUT_MS = 1000;
static const uint8_t BIT_WRITE_READ_TRIES = 3;

// Default of vreg_timeout: three poll intervals, but at least this long
static const uint32_t VREG_TIMEOUT_MIN_MS = 60000;

// Public VREG register IDs (VE.Can-registers-public.pdf)
static const uint16_t VREG_PRODUCT_ID    = 0x0100;  // un8 identifier, un16 product id, un8 flags
static const uint16_t VREG_FIRMWARE_VERSION = 0x0102;  // un8 identifier, un24 BCD version
static const uint16_t VREG_SERIAL_NUMBER = 0x010A;  // string32 (fast packet)
static const uint16_t VREG_MODEL_NAME    = 0x010B;  // string32 (fast packet)
static const uint16_t VREG_DEVICE_STATE  = 0x0201;
static const uint16_t VREG_TIME_TO_GO    = 0x0FFE;  // un16, minutes
static const uint16_t VREG_SOC           = 0x0FFF;  // un16, 0.01 %

// History values (VE.Can-registers-public.pdf, "History values (new)")
static const uint16_t VREG_HIST_CUMULATIVE_AH = 0x0305;  // sn32, 0.1 Ah drawn from the battery
static const uint16_t VREG_HIST_MIN_VOLTAGE   = 0x0306;  // sn32, 0.01 V lowest main battery voltage


// Relay (VE.Can-registers-public.pdf, "Relay settings")
static const uint16_t VREG_RELAY_CONTROL = 0x034E;  // un8: 0 = open, 1 = closed (only in mode 2)
static const uint16_t VREG_RELAY_MODE    = 0x034F;  // un8: 0 alarm, 1 charger, 2 remote, 3 always open, ...
static const uint8_t RELAY_MODE_REMOTE   = 2;

// Lynx BMS error code (register list, un8). Numbering = bit list of 0x0372, see
// lynx_error_text() and docs/VREG.md ("Comparison with the GX").
static const uint16_t VREG_BMS_ERROR = 0x2101;
// Lynx BMS state (register list, un8): 9 = running, numbering as 0x0371, see lynx_bms_state_text()
static const uint16_t VREG_BMS_STATE = 0x2102;
// Device mode (documented, un8): 1 charger only, 2 inverter only, 3 on, 4 off, 5 eco
static const uint16_t VREG_DEVICE_MODE = 0x0200;
// Uptime (documented, un32, s). A Lynx Smart BMS broadcasts it about every 0.7 s.
static const uint16_t VREG_UPTIME = 0x0120;
// Lynx error history (register list, not documented; docs/VREG.md "Register scan"):
// 0x2110 = codes of the last four errors (one byte each, newest first, numbering as 0x2101),
// 0x2115-0x2118 = uptime in s when each of them happened, 0xFFFFFFFF = no time stamp.
static const uint16_t VREG_BMS_ERROR_HISTORY = 0x2110;
static const uint16_t VREG_BMS_ERROR_TIME_1 = 0x2115;
// Lynx distributor fuse names (strings, fast packet): 0x2160 + 4 * distributor + fuse - 1,
// distributor 0-3 = A-D, fuse 1-4 (only distributor A checked on a device).
static const uint16_t VREG_FUSE_NAME_BASE = 0x2160;

// BMS flags (VE_REG_BMS_FLAGS, un32 bitfield). Bit positions from victronenergy/venus#357,
// confirmed on a Lynx Smart BMS (both set while charging and discharging are allowed).
static const uint16_t VREG_BMS_FLAGS = 0x2100;
static const uint32_t BMS_FLAG_ALLOWED_TO_CHARGE    = 1UL << 25;
static const uint32_t BMS_FLAG_ALLOWED_TO_DISCHARGE = 1UL << 26;
// Lynx alarm bit field (register list, un32), 2 bits per alarm (docs/VREG.md)
static const uint16_t VREG_BMS_ALARMS = 0x2107;

// Publishes a value; NAN ("not available") sets the sensor to unknown, once, so that an old
// value does not look valid.
void publish_or_unknown(sensor::Sensor *s, float value);

class VictronVecan : public PollingComponent {
 public:
  VictronVecan() : PollingComponent(10000) {}

  void set_canbus(canbus::Canbus *canbus) { canbus_ = canbus; }
  void set_vreg_poll_interval(uint32_t ms) { set_update_interval(ms); }
  void set_bms_timeout(uint32_t ms) { bms_timeout_ms_ = ms; }
  // Values of a register that was not received for this long become unknown (0 = never)
  void set_vreg_timeout(uint32_t ms) { vreg_timeout_ms_ = ms; }
  // Address used by another hub on this ESP: its claims are not received here
  void reserve_address(uint8_t addr) { mark_claimed(addr); }
  // Own preferred CAN address (claimed via PGN 60928, may move on conflicts)
  void set_address(uint8_t addr) { preferred_addr_ = addr; own_addr_ = addr; }
  // Fix the BMS address instead of auto-discovery (needed with several batteries on one bus)
  void set_bms_address(uint8_t addr) { bms_src_addr_ = addr; fixed_bms_addr_ = true; }
  // Request neighbouring registers with one masked request (VREQ mask) instead of one each
  void set_group_requests(bool enable) { group_requests_ = enable; }
  // Log every frame on the bus (tag victron_vecan.frame), VREGs decoded, for reverse engineering
  void set_dump_frames(bool enable) { dump_frames_ = enable; }

  // Sensors — PGN 127508: Battery Status
  void set_voltage_sensor(sensor::Sensor *s)     { voltage_ = s; }
  void set_current_sensor(sensor::Sensor *s)     { current_ = s; }
  void set_temperature_sensor(sensor::Sensor *s) { temperature_ = s; }

  // Sensors — PGN 127506: DC Detailed Status
  void set_soc_sensor(sensor::Sensor *s)         { soc_ = s; }
  void set_time_to_go_sensor(sensor::Sensor *s)  { time_to_go_ = s; }

  // VREG sensors (deprecated in the hub, use the sensor platform)
  void set_soc_vreg_sensor(sensor::Sensor *s)         { soc_vreg_ = s; }
  void set_time_to_go_vreg_sensor(sensor::Sensor *s)  { ttg_vreg_ = s; }
  void set_cumulative_ah_drawn_sensor(sensor::Sensor *s) { cumulative_ah_ = s; }
  void set_history_min_voltage_sensor(sensor::Sensor *s) { hist_min_voltage_ = s; }

  // Binary sensors — PGN 127501: Switch Bank Status
  void set_contactor_sensor(binary_sensor::BinarySensor *s)    { contactor_ = s; }
  void set_alarm_sensor(binary_sensor::BinarySensor *s)        { alarm_ = s; }
  void set_low_voltage_sensor(binary_sensor::BinarySensor *s)  { low_voltage_ = s; }
  void set_high_voltage_sensor(binary_sensor::BinarySensor *s) { high_voltage_ = s; }

  // VREG binary sensors
  void set_allow_charge_sensor(binary_sensor::BinarySensor *s)    { allow_charge_ = s; }
  void set_allow_discharge_sensor(binary_sensor::BinarySensor *s) { allow_discharge_ = s; }

  // Text sensor — PGN 126996 / VREG 0x010B: product name
  void set_product_name_sensor(text_sensor::TextSensor *s) { product_name_ = s; }

  void setup() override;
  void loop() override;    // transmit queue, address claim, BMS timeout
  void update() override;  // PollingComponent: starts one VREG poll cycle
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void on_frame(uint32_t can_id, bool rtr, const std::vector<uint8_t> &data);

  // --- Interface for platforms (switch, sensor, number, text_sensor) ---
  // Called for every VREG frame from the BMS (values, and VACK/NACK with regId 0x0002).
  using VregListener = std::function<void(uint16_t vreg, const std::vector<uint8_t> &data)>;
  void add_vreg_listener(VregListener listener) { vreg_listeners_.push_back(std::move(listener)); }
  // Called when the BMS goes offline (bms_timeout), so platforms can invalidate their values.
  void add_offline_listener(std::function<void()> listener) { offline_listeners_.push_back(std::move(listener)); }
  // Called when a register was not received for vreg_timeout although the BMS is online.
  // Static registers (stop_polling) never expire.
  void add_vreg_expired_listener(uint16_t vreg_id, std::function<void()> listener) {
    expired_listeners_.push_back({vreg_id, std::move(listener)});
  }
  // Adds a register to the poll cycle (in addition to the hub's own sensors).
  // single = never part of a group request: for string registers (fast packet), because a
  // masked request makes the BMS send all strings of the block at once (docs/VREG.md).
  void add_poll_register(uint16_t vreg_id, bool single = false);
  // Removes a register from the poll cycle, e.g. a static value once it has been received.
  void stop_polling(uint16_t vreg_id);
  // Writes a VREG on the BMS (destination specific, value little endian, len 0/1/2/4 bytes;
  // len 0 = command without payload, e.g. 0x1030 clear history).
  // Returns false if bms_address is not configured (no writes to an auto-discovered device), no own
  // address could be claimed or the CAN driver did not accept the frame.
  bool write_vreg(uint16_t vreg_id, uint32_t value, uint8_t len);
  // Sets or clears the bits of `mask` in an un32 bit field. The register is read first and
  // written when the answer arrives, one write at a time, so neither another entity's change
  // nor one made elsewhere (VictronConnect, GX) is undone. Same return value as write_vreg().
  bool write_vreg_bits(uint16_t vreg_id, uint32_t mask, bool on);
  // Writes a string register (e.g. a Lynx fuse name): up to 4 characters as one frame, longer ones
  // as a fast packet (PGN 126720) addressed to the BMS. Same return value as write_vreg().
  bool write_vreg_string(uint16_t vreg_id, const std::string &value);
  bool is_bms_online() const { return bms_online_; }

 protected:
  std::vector<VregListener> vreg_listeners_;
  std::vector<std::function<void()>> offline_listeners_;
  struct ExpiredListener {
    uint16_t reg;
    std::function<void()> callback;
  };
  std::vector<ExpiredListener> expired_listeners_;
  std::vector<uint16_t> static_registers_;  // received once and no longer polled
  std::vector<uint16_t> extra_poll_registers_;
  bool setup_done_{false};

  canbus::Canbus *canbus_{nullptr};

  // PGN sensors
  sensor::Sensor *voltage_{nullptr};
  sensor::Sensor *current_{nullptr};
  sensor::Sensor *temperature_{nullptr};
  sensor::Sensor *soc_{nullptr};
  sensor::Sensor *time_to_go_{nullptr};

  // VREG sensors
  sensor::Sensor *soc_vreg_{nullptr};
  sensor::Sensor *ttg_vreg_{nullptr};
  sensor::Sensor *cumulative_ah_{nullptr};
  sensor::Sensor *hist_min_voltage_{nullptr};

  // PGN binary sensors
  binary_sensor::BinarySensor *contactor_{nullptr};
  binary_sensor::BinarySensor *alarm_{nullptr};
  binary_sensor::BinarySensor *low_voltage_{nullptr};
  binary_sensor::BinarySensor *high_voltage_{nullptr};

  // VREG binary sensors
  binary_sensor::BinarySensor *allow_charge_{nullptr};
  binary_sensor::BinarySensor *allow_discharge_{nullptr};

  text_sensor::TextSensor *product_name_{nullptr};

  // --- BMS address and presence ---
  uint8_t bms_src_addr_{VECAN_BROADCAST};
  bool fixed_bms_addr_{false};
  uint32_t bms_timeout_ms_{30000};
  uint32_t last_rx_ms_{0};
  bool bms_online_{false};
  uint32_t vreg_timeout_ms_{VREG_TIMEOUT_MIN_MS};
  uint32_t last_expiry_check_ms_{0};
  void check_expired_vregs(uint32_t now);
  // true if `src` is (or, during discovery, may become) the BMS
  bool accept_bms_frame(uint8_t src) const {
    return bms_src_addr_ == VECAN_BROADCAST || src == bms_src_addr_;
  }
  void mark_bms_seen(uint8_t src);
  void set_bms_offline();

  // --- Own address (ISO address claim, PGN 60928) ---
  uint8_t preferred_addr_{0x40};
  uint8_t own_addr_{0x40};
  uint64_t iso_name_{0};
  bool claim_pending_{true};
  uint32_t claimed_by_others_[8]{};  // bitmap of addresses other nodes claimed
  void mark_claimed(uint8_t addr) { claimed_by_others_[addr >> 5] |= 1UL << (addr & 31); }
  bool is_claimed(uint8_t addr) const { return claimed_by_others_[addr >> 5] & (1UL << (addr & 31)); }
  bool claim_sent_{false};  // nothing else is sent before the first claim went out
  bool can_transmit() const { return own_addr_ != VECAN_NULL_ADDR && claim_sent_; }
  void handle_address_claim(uint8_t src, const std::vector<uint8_t> &data);
  void handle_iso_request(uint8_t src, uint8_t dest, const std::vector<uint8_t> &data);
  // Pending fast-packet frames of our own product information (PGN 126996)
  std::vector<std::vector<uint8_t>> product_info_tx_;
  uint8_t product_info_seq_{0};
  // Pending fast-packet frames of a string write (PGN 126720 to the BMS), sent one per loop
  std::vector<std::vector<uint8_t>> vreg_fp_tx_;
  uint8_t vreg_fp_seq_{0};
  void send_address_claim();

  // --- Transmit ---
  bool check_writable(uint16_t vreg_id);
  uint32_t last_tx_ms_{0};
  bool tx_failed_{false};  // the last transmission failed
  // Returns false if the CAN driver did not accept the frame
  bool send_frame(uint32_t pgn, uint8_t priority, uint8_t dest, const std::vector<uint8_t> &data);

  // Pending bit field writes, one entry per register: QUEUED -> read request -> READING ->
  // write -> WRITING -> done, or QUEUED again when more bits were changed in the meantime.
  enum BitWriteState : uint8_t { BIT_QUEUED, BIT_READING, BIT_WRITING };
  struct BitWrite {
    uint16_t reg;
    uint32_t mask;   // bits still to be changed
    uint32_t bits;   // their new values
    BitWriteState state;
    uint8_t reads;   // read requests sent so far
    uint32_t since;  // time of the last request / write
  };
  std::vector<BitWrite> bit_writes_;
  bool send_bit_write_request(uint32_t now);
  void check_bit_write_timeouts(uint32_t now);
  void handle_bit_write_report(uint16_t reg, const std::vector<uint8_t> &data);
  void handle_bit_write_nack(uint16_t reg);

  // VREG poll cycle: update() builds the request queue, loop() sends one request
  // every VREG_TX_SPACING_MS until the queue is done.
  std::vector<uint16_t> vreg_poll_list_;
  struct PollRequest {
    uint16_t reg;
    uint16_t mask;   // 0xFFFF = single register
    int16_t group;   // index into poll_groups_, -1 for a single request
  };
  std::vector<PollRequest> poll_queue_;
  size_t poll_next_{0};
  bool poll_active_{false};
  bool poll_overrun_logged_{false};
  void build_poll_queue(uint32_t now);

  // Group requests (see plan_vreg_groups). A group whose request gets no answer twice
  // in a row, or a NACK, is split into single requests for good; members that did not
  // answer a group request are additionally requested on their own in the next cycle.
  struct PollGroup {
    VregGroupPlan plan;
    uint32_t last_request_ms{0};
    bool requested{false};  // requested in the previous cycle
    uint8_t silent{0};      // cycles in a row without any answer
    bool disabled{false};
  };
  bool group_requests_{false};
  bool dump_frames_{false};
  FastPacketAssembler dump_fast_packets_;  // separate from the BMS assembler: all nodes
  void dump_frame(uint32_t can_id, uint32_t pgn, uint8_t src, uint8_t dest, const std::vector<uint8_t> &data);
  bool groups_dirty_{true};
  std::vector<PollGroup> poll_groups_;
  std::vector<uint32_t> disabled_groups_;  // (base << 16) | mask
  std::vector<uint16_t> single_registers_;  // never grouped, see add_poll_register()
  void rebuild_poll_groups();
  void disable_poll_group(PollGroup &g, const char *reason);
  bool handle_group_nack(uint16_t reg, uint16_t code);
  // Registers the BMS broadcasts on its own (received within half a poll
  // interval) are skipped in the poll cycle.
  VregRxTracker vreg_rx_;
  void remove_poll_register(uint16_t vreg_id);
  void drop_unsupported_vreg(uint16_t vreg_id);

  // Product name via ISO request (PGN 126996) and VREG 0x010B
  bool product_info_received_{false};
  uint32_t last_iso_request_ms_{0};
  void publish_product_name(const std::string &name, const char *source);

  void parse_vreg_response(uint8_t src, const std::vector<uint8_t> &data);
  void parse_iso_ack(uint8_t src, const std::vector<uint8_t> &data);
  void parse_product_info(const std::vector<uint8_t> &data);

  FastPacketAssembler fast_packets_;
};

}  // namespace victron_vecan
}  // namespace esphome
