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

// Public VREG register IDs (VE.Can-registers-public.pdf)
static const uint16_t VREG_MODEL_NAME    = 0x010B;  // string32 (fast packet)
static const uint16_t VREG_DEVICE_STATE  = 0x0201;
static const uint16_t VREG_TIME_TO_GO    = 0x0FFE;  // un16, minutes
static const uint16_t VREG_SOC           = 0x0FFF;  // un16, 0.01 %

// History values (VE.Can-registers-public.pdf, "History values (new)")
static const uint16_t VREG_HIST_CUMULATIVE_AH = 0x0305;  // sn32, 0.1 Ah drawn from the battery
static const uint16_t VREG_HIST_MIN_VOLTAGE   = 0x0306;  // sn32, 0.01 V lowest main battery voltage

// Live min/max cell voltage (VE_REG_BATTERY_MIN_MAX_CELL_VOLTAGE, reg-info list).
// Layout assumed like its documented history twin 0x0384 (un16 min + un16 max, 0.01 V).
// The Lynx Smart BMS does not seem to implement it (no answer in tests).
static const uint16_t VREG_MIN_MAX_CELL_V = 0x0385;

// Relay (VE.Can-registers-public.pdf, "Relay settings")
static const uint16_t VREG_RELAY_CONTROL = 0x034E;  // un8: 0 = open, 1 = closed (only in mode 2)
static const uint16_t VREG_RELAY_MODE    = 0x034F;  // un8: 0 alarm, 1 charger, 2 remote, 3 always open, ...
static const uint8_t RELAY_MODE_REMOTE   = 2;

// BMS flags (VE_REG_BMS_FLAGS, un32 bitfield). Bit positions from victronenergy/venus#357,
// confirmed on a Lynx Smart BMS (both set while charging and discharging are allowed).
static const uint16_t VREG_BMS_FLAGS = 0x2100;
static const uint32_t BMS_FLAG_ALLOWED_TO_CHARGE    = 1UL << 25;
static const uint32_t BMS_FLAG_ALLOWED_TO_DISCHARGE = 1UL << 26;

class VictronVecan : public PollingComponent {
 public:
  VictronVecan() : PollingComponent(10000) {}

  void set_canbus(canbus::Canbus *canbus) { canbus_ = canbus; }
  void set_vreg_poll_interval(uint32_t ms) { set_update_interval(ms); }
  void set_bms_timeout(uint32_t ms) { bms_timeout_ms_ = ms; }
  // Own preferred CAN address (claimed via PGN 60928, may move on conflicts)
  void set_address(uint8_t addr) { preferred_addr_ = addr; own_addr_ = addr; }
  // Fix the BMS address instead of auto-discovery (needed with several batteries on one bus)
  void set_bms_address(uint8_t addr) { bms_src_addr_ = addr; fixed_bms_addr_ = true; }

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
  void set_min_cell_voltage_sensor(sensor::Sensor *s) { min_cell_v_ = s; }
  void set_max_cell_voltage_sensor(sensor::Sensor *s) { max_cell_v_ = s; }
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
  // Adds a register to the poll cycle (in addition to the hub's own sensors).
  void add_poll_register(uint16_t vreg_id);
  // Writes a VREG on the BMS (destination specific, value little endian, len 1/2/4 bytes).
  // Returns false if the BMS address is not known yet or no own address could be claimed.
  bool write_vreg(uint16_t vreg_id, uint32_t value, uint8_t len);
  bool is_bms_online() const { return bms_online_; }

 protected:
  std::vector<VregListener> vreg_listeners_;
  std::vector<std::function<void()>> offline_listeners_;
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
  sensor::Sensor *min_cell_v_{nullptr};
  sensor::Sensor *max_cell_v_{nullptr};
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
  void handle_iso_request(uint8_t dest, const std::vector<uint8_t> &data);
  void send_address_claim();

  // --- Transmit ---
  uint32_t last_tx_ms_{0};
  void send_frame(uint32_t pgn, uint8_t priority, uint8_t dest, const std::vector<uint8_t> &data);

  // VREG poll cycle: update() starts it, loop() sends one request every
  // VREG_TX_SPACING_MS until every register in the list has been requested.
  std::vector<uint16_t> vreg_poll_list_;
  size_t poll_next_{0};
  bool poll_active_{false};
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
