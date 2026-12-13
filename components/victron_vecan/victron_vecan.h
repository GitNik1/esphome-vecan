#pragma once

#include "esphome/core/component.h"
#include "esphome/components/canbus/canbus.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace esphome {
namespace victron_vecan {

// NMEA2000 PGNs broadcast by Lynx Smart BMS
static const uint32_t PGN_PRODUCT_INFO    = 126996;
static const uint32_t PGN_SWITCH_BANK     = 127501;
static const uint32_t PGN_DC_STATUS       = 127506;
static const uint32_t PGN_BATTERY_STATUS  = 127508;

// Victron proprietary VREG PGN (0xEF00 = 61184)
static const uint32_t PGN_VREG = 61184;

// VREG frame layout (VE.Can-registers-public.pdf, "Victron registers"):
//   bytes 0-1: manufacturer 0x66 0x99
//   bytes 2-3: regId (little endian)
//   bytes 4-7: data
// A request is sent as regId 0x0001 ("Victron Request") with the requested
// register in bytes 4-5. A NACK is regId 0x0002 with the register in bytes 4-5
// and the error code in bytes 6-7 (0x8000 = register not supported).
static const uint8_t VREG_MFR_LOW  = 0x66;
static const uint8_t VREG_MFR_HIGH = 0x99;
static const uint16_t VREG_CMD_REQUEST = 0x0001;
static const uint16_t VREG_CMD_ACK     = 0x0002;
static const uint16_t VREG_ERR_NOT_SUPPORTED = 0x8000;

// CAN source address used by this component on the bus
static const uint8_t VECAN_SRC_ADDR    = 0x40;
static const uint8_t VECAN_BROADCAST   = 0xFF;

// Minimum gap between two VREG requests within one poll cycle
static const uint32_t VREG_TX_SPACING_MS = 50;

// Public VREG register IDs (VE.Can-registers-public.pdf)
static const uint16_t VREG_DEVICE_STATE  = 0x0201;
static const uint16_t VREG_TIME_TO_GO    = 0x0FFE;  // un16, minutes
static const uint16_t VREG_SOC           = 0x0FFF;  // un16, 0.01 %
static const uint16_t VREG_CAPACITY      = 0x1000;
static const uint16_t VREG_CHARGED_V     = 0x1001;

// History values (VE.Can-registers-public.pdf, "History values (new)")
static const uint16_t VREG_HIST_CUMULATIVE_AH = 0x0305;  // sn32, 0.1 Ah drawn from the battery
static const uint16_t VREG_HIST_MIN_VOLTAGE   = 0x0306;  // sn32, 0.01 V lowest main battery voltage

// Live min/max cell voltage (VE_REG_BATTERY_MIN_MAX_CELL_VOLTAGE, reg-info list).
// The public PDF only documents the layout of its history twin 0x0384
// (un16 min + un16 max, 0.01 V, 0xFFFF = n/a); 0x0385 is assumed to match.
// Devices that do not implement it answer with a NACK, after which polling stops.
static const uint16_t VREG_MIN_MAX_CELL_V = 0x0385;

// Relay (VE.Can-registers-public.pdf, "Relay settings")
static const uint16_t VREG_RELAY_CONTROL = 0x034E;  // un8: 0 = open, 1 = closed (only in mode 2)
static const uint16_t VREG_RELAY_MODE    = 0x034F;  // un8: 0 alarm, 1 charger, 2 remote, 3 always open, ...
static const uint8_t RELAY_MODE_REMOTE   = 2;

// BMS flags (VE_REG_BMS_FLAGS, un32 bitfield, reg-info list). Bit positions for
// allowed-to-charge/-discharge come from a Victron maintainer comment in
// victronenergy/venus issue #357 (2018) and are not in the public PDF.
// Earlier versions polled 0x2027/0x2028, which are not BMS registers
// (0x2027 = VE_REG_LINK_TOTAL_DC_INPUT_POWER).
static const uint16_t VREG_BMS_FLAGS = 0x2100;
static const uint32_t BMS_FLAG_ALLOWED_TO_CHARGE    = 1UL << 25;
static const uint32_t BMS_FLAG_ALLOWED_TO_DISCHARGE = 1UL << 26;

// NMEA2000 29-bit CAN ID helpers
inline uint32_t pgn_from_can_id(uint32_t can_id) {
  uint32_t pf = (can_id >> 16) & 0xFF;
  if (pf < 240) {
    return (can_id >> 8) & 0x1FF00;
  } else {
    return (can_id >> 8) & 0x1FFFF;
  }
}

inline uint8_t src_from_can_id(uint32_t can_id) { return can_id & 0xFF; }

class VictronVecan : public PollingComponent {
 public:
  VictronVecan() : PollingComponent(10000) {}

  void set_canbus(canbus::Canbus *canbus) { canbus_ = canbus; }
  void set_vreg_poll_interval(uint32_t ms) { set_update_interval(ms); }
  void set_bms_timeout(uint32_t ms) { bms_timeout_ms_ = ms; }

  // Sensors — PGN 127508: Battery Status
  void set_voltage_sensor(sensor::Sensor *s)     { voltage_ = s; }
  void set_current_sensor(sensor::Sensor *s)     { current_ = s; }
  void set_temperature_sensor(sensor::Sensor *s) { temperature_ = s; }

  // Sensors — PGN 127506: DC Detailed Status
  void set_soc_sensor(sensor::Sensor *s)         { soc_ = s; }
  void set_time_to_go_sensor(sensor::Sensor *s)  { time_to_go_ = s; }

  // VREG sensors (override / complement PGN values)
  void set_soc_vreg_sensor(sensor::Sensor *s)         { soc_vreg_ = s; }
  void set_time_to_go_vreg_sensor(sensor::Sensor *s)  { ttg_vreg_ = s; }
  void set_min_cell_voltage_sensor(sensor::Sensor *s) { min_cell_v_ = s; }
  void set_max_cell_voltage_sensor(sensor::Sensor *s) { max_cell_v_ = s; }

  // VREG history sensors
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

  // Text sensor — PGN 126996: Product Info
  void set_product_name_sensor(text_sensor::TextSensor *s) { product_name_ = s; }

  void setup() override;
  void loop() override;    // sends queued VREG requests, watches the BMS timeout
  void update() override;  // PollingComponent: starts one VREG poll cycle
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void on_frame(uint32_t can_id, bool rtr, const std::vector<uint8_t> &data);

  // --- Interface for platforms (e.g. switch) ---
  // Called for every VREG frame from the BMS (values and VACK/NACK, regId 0x0002).
  using VregListener = std::function<void(uint16_t vreg, const std::vector<uint8_t> &data)>;
  void add_vreg_listener(VregListener listener) { vreg_listeners_.push_back(std::move(listener)); }
  // Called when the BMS goes offline (bms_timeout), so platforms can invalidate their values.
  void add_offline_listener(std::function<void()> listener) { offline_listeners_.push_back(std::move(listener)); }
  // Adds a register to the poll cycle (in addition to the hub's own sensors).
  void add_poll_register(uint16_t vreg_id);
  // Writes a VREG on the BMS (destination specific, value little endian, len 1/2/4 bytes).
  // Returns false if the BMS address is not known yet.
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

  // Source address of the BMS on the bus (discovered from incoming frames)
  uint8_t bms_src_addr_{VECAN_BROADCAST};

  // VREG poll cycle: update() starts it, loop() sends one request every
  // VREG_TX_SPACING_MS until every register in the list has been requested.
  std::vector<uint16_t> vreg_poll_list_;
  size_t poll_next_{0};
  bool poll_active_{false};
  uint32_t last_tx_ms_{0};

  // BMS presence: any frame from the BMS refreshes last_rx_ms_; after
  // bms_timeout_ms_ without frames all values are invalidated.
  uint32_t bms_timeout_ms_{30000};
  uint32_t last_rx_ms_{0};
  bool bms_online_{false};
  void mark_bms_seen(uint8_t src);
  void set_bms_offline();

  void send_vreg_request(uint8_t dest, uint16_t vreg_id);
  void parse_vreg_response(uint8_t src, const std::vector<uint8_t> &data);
  void drop_unsupported_vreg(uint16_t vreg_id);

  void parse_battery_status(const std::vector<uint8_t> &data);
  void parse_dc_detailed_status(const std::vector<uint8_t> &data);
  void parse_switch_bank_status(const std::vector<uint8_t> &data);
  void parse_product_info(const std::vector<uint8_t> &data);

  // NMEA2000 fast-packet reassembly
  struct FastPacket {
    uint8_t sequence_id{0xFF};
    uint8_t total_frames{0};
    uint8_t received_frames{0};
    std::vector<uint8_t> data;
  };
  std::map<uint32_t, FastPacket> fast_packets_;
  bool reassemble_fast_packet(uint32_t pgn, const std::vector<uint8_t> &frame, std::vector<uint8_t> &out);
};

}  // namespace victron_vecan
}  // namespace esphome
