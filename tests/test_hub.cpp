// Host tests of the hub and platform logic (writes, timeouts) against the ESPHome stand-ins in
// tests/stubs. A small Lynx model answers requests and writes. Build and run: see README "Tests".
#include "esphome/components/victron_vecan/victron_vecan.h"
#include "../components/victron_vecan/number/victron_vecan_vreg_number.h"
#include "../components/victron_vecan/sensor/victron_vecan_vreg_sensor.h"
#include "../components/victron_vecan/switch/victron_vecan_vreg_switch.h"
#include "../components/victron_vecan/text_sensor/victron_vecan_vreg_text.h"

#include <cstdio>
#include <map>

uint32_t esphome::test_millis = 1000;
using namespace esphome;
using namespace esphome::victron_vecan;
using Bytes = std::vector<uint8_t>;

static int checks = 0, failed = 0;
#define CHECK(cond) \
  do { \
    checks++; \
    if (!(cond)) { \
      failed++; \
      std::printf("%s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
  } while (0)

static const uint8_t BMS = 0x29;

struct Rig {
  canbus::Canbus can;
  VictronVecan hub;
  std::map<uint16_t, uint32_t> regs;  // registers the model answers
  std::vector<uint32_t> writes;       // values written to 0x2103
  bool answer = true;
  int nack_writes = 0;
  size_t seen = 0;

  explicit Rig(bool fixed_address = true) {
    hub.set_canbus(&can);
    if (fixed_address) hub.set_bms_address(BMS);
    hub.setup();
  }
  void rx(uint32_t pgn, uint8_t dest, const Bytes &d) { can.cb(make_can_id(7, pgn, dest, BMS), true, false, d); }
  void report(uint16_t reg, uint32_t value) { rx(PGN_VREG, 0xFF, vreg_write_frame(reg, value, 4)); }
  void battery() { rx(PGN_BATTERY_STATUS, 0xFF, {0, 0x32, 5, 0xD5, 0xFF, 0x77, 0x74, 1}); }
  void bms() {
    for (; seen < can.tx.size(); seen++) {
      auto frame = can.tx[seen];
      if (pgn_from_can_id(frame.first) != PGN_VREG) continue;
      uint16_t reg = le16(frame.second, 2);
      if (reg == VREG_CMD_REQUEST) {
        reg = le16(frame.second, 4);
        if (answer && regs.count(reg)) report(reg, regs[reg]);
        continue;
      }
      if (reg == 0x2103) writes.push_back(le32(frame.second, 4));
      if (nack_writes > 0) {
        nack_writes--;
        rx(PGN_VREG, 0x40, vreg_ack_frame(reg, 0x8300));
      } else if (answer) {
        regs[reg] = le32(frame.second, 4);
        report(reg, regs[reg]);
      }
    }
  }
  void run(uint32_t ms, bool online = true) {
    for (uint32_t t = 0; t < ms; t += 10) {
      test_millis += 10;
      if (online && test_millis % 500 == 0) battery();
      hub.loop();
      bms();
    }
  }
};

static void init_switch(Rig &r, VictronVecanVregSwitch &s, uint32_t mask) {
  s.set_parent(&r.hub);
  s.set_register(0x2103);
  s.set_mask(mask);
  s.setup();
}

static void test_bit_writes() {
  Rig r;
  VictronVecanVregSwitch a, b, c;
  init_switch(r, a, 0x01);
  init_switch(r, b, 0x02);
  init_switch(r, c, 0x08);
  r.regs[0x2103] = 0x80;
  r.run(1000);

  // Two switches at once: one write with both bits, foreign bits kept
  a.set(true);
  b.set(true);
  r.run(500);
  CHECK(r.regs[0x2103] == 0x83);
  CHECK(r.writes.size() == 1);
  CHECK(a.state && b.state && !c.state);

  // Changed elsewhere without a broadcast: the fresh value is used
  r.regs[0x2103] = 0x03;
  c.set(true);
  r.run(500);
  CHECK(r.regs[0x2103] == 0x0B);

  // Already set: nothing is written
  size_t n = r.writes.size();
  c.set(true);
  r.run(500);
  CHECK(r.writes.size() == n);

  // A change while a write is under way follows after it
  a.set(false);
  r.hub.loop();
  test_millis += 60;
  r.hub.loop();                     // read request sent
  r.answer = false;
  r.report(0x2103, 0x0B);           // -> write without bit 0, not confirmed yet
  b.set(false);
  r.report(0x2103, 0x0A);
  r.regs[0x2103] = 0x0A;
  r.seen = r.can.tx.size();
  r.answer = true;
  r.run(500);
  CHECK(r.regs[0x2103] == 0x08);

  // Rejected write: a change requested meanwhile is still carried out, no endless retry
  n = r.writes.size();
  r.nack_writes = 1;
  a.set(true);
  r.run(3000);
  CHECK(r.regs[0x2103] == 0x08);
  CHECK(r.writes.size() == n + 1);

  // No answer to the read: given up without writing
  n = r.writes.size();
  r.answer = false;
  a.set(true);
  r.run(5000);
  r.answer = true;
  r.run(5000);
  CHECK(r.writes.size() == n);

  // Offline: pending changes are dropped, not carried out after the reconnect
  r.answer = false;
  r.run(29500, false);
  a.set(true);
  r.run(700, false);
  CHECK(!r.hub.is_bms_online());
  r.answer = true;
  r.run(3000);
  CHECK(r.hub.is_bms_online());
  CHECK(r.writes.size() == n);
}

static void test_rejected_keeps_queued() {
  Rig r;
  VictronVecanVregSwitch a, b;
  init_switch(r, a, 0x01);
  init_switch(r, b, 0x02);
  r.run(1000);
  a.set(true);
  test_millis += 60;
  r.hub.loop();
  r.report(0x2103, 0);  // -> write bit 0
  b.set(true);
  r.seen = r.can.tx.size();
  r.regs[0x2103] = 0;
  r.rx(PGN_VREG, 0x40, vreg_ack_frame(0x2103, 0x8300));
  r.run(500);
  CHECK(r.regs[0x2103] == 0x02);
}

static void test_not_available() {
  Rig r;
  sensor::Sensor ttg;
  r.hub.set_time_to_go_sensor(&ttg);
  VictronVecanVregSensor ccl;
  ccl.set_parent(&r.hub);
  ccl.set_register(0x0391);
  ccl.set_multiplier(0.1f);
  ccl.setup();
  VictronVecanVregNumber num;
  num.set_parent(&r.hub);
  num.set_register(0x0391);
  num.setup();
  r.battery();

  r.report(0x0391, 0xFFFF);
  CHECK(!ccl.has_state());  // nothing published before the first value
  r.report(0x0391, 1500);
  CHECK(std::fabs(ccl.state - 150.0f) < 0.01f);
  CHECK(num.state == 1500.0f);
  r.report(0x0391, 0xFFFF);
  CHECK(std::isnan(ccl.state));
  CHECK(std::isnan(num.state));
  r.report(0x0391, 0);
  CHECK(ccl.state == 0.0f);

  auto dc = [&](uint8_t lo, uint8_t hi, uint8_t seq) {
    for (auto &f : fast_packet_frames({0, 0, 0, 70, 0xFF, lo, hi, 0xFF, 0xFF, 0xFF, 0xFF}, seq))
      r.rx(PGN_DC_STATUS, 0xFF, f);
  };
  dc(100, 0, 0);
  CHECK(ttg.state == 100.0f);
  dc(0xFF, 0xFF, 1);  // charging
  CHECK(std::isnan(ttg.state));
}

static void test_vreg_timeout() {
  Rig r;
  VictronVecanVregSensor ccl;
  ccl.set_parent(&r.hub);
  ccl.set_register(0x0391);
  ccl.setup();
  VictronVecanVregText serial;  // static: read once, never expires
  serial.set_parent(&r.hub);
  serial.set_type(TEXT_SERIAL);
  serial.setup();
  r.battery();
  r.report(0x0391, 1500);
  r.rx(PGN_VREG, 0xFF, {0x66, 0x99, 0x0A, 0x01, 'H', 'Q', '1', 0});
  r.run(55000);
  CHECK(ccl.state == 1500.0f);
  r.run(10000);
  CHECK(std::isnan(ccl.state));
  CHECK(serial.state == "HQ1");
  r.report(0x0391, 1400);
  CHECK(ccl.state == 1400.0f);

  r.hub.set_vreg_timeout(0);  // off
  r.run(120000);
  CHECK(ccl.state == 1400.0f);
}

static void test_alarm_text() {
  Rig r;
  VictronVecanVregText t;
  t.set_parent(&r.hub);
  t.set_type(TEXT_BMS_ALARMS);
  t.setup();
  r.battery();
  r.report(0x2107, 0x05551555);
  CHECK(t.state == "0x05551555");
  r.report(0x2107, 0x05551556);
  CHECK(t.state == "0x05551556");
}

static void test_empty_fuse_name() {
  Rig r;
  VictronVecanVregText t;
  t.set_parent(&r.hub);
  t.set_type(TEXT_FUSE_NAME);
  t.set_index(2);
  t.setup();
  r.run(1000);
  for (auto &f : fast_packet_frames({0x66, 0x99, 0x62, 0x21}, 0)) r.rx(PGN_VREG_FP, 0xFF, f);
  CHECK(t.has_state());
  CHECK(t.state.empty());
  r.can.tx.clear();
  r.seen = 0;
  test_millis += 20000;
  r.battery();
  r.hub.update();
  r.run(1000);
  for (auto &f : r.can.tx) CHECK(le16(f.second, 4) != 0x2162);  // not polled any more
  for (auto &f : fast_packet_frames({0x66, 0x99, 0x62, 0x21, 'X'}, 1)) r.rx(PGN_VREG_FP, 0xFF, f);
  CHECK(t.state == "X");
}

static void test_nack_for_other_nodes() {
  Rig r;
  r.run(1000);
  CHECK(r.hub.is_bms_online());
  r.can.tx.clear();
  auto from_gx = [&](uint8_t dest) {
    r.can.cb(make_can_id(7, PGN_VREG, dest, 0xE1), true, false, vreg_request_frame(0xDF01));
  };
  from_gx(0x40);
  CHECK(r.can.tx.size() == 1);
  CHECK(dest_from_can_id(r.can.tx.at(0).first) == 0xE1);
  CHECK(r.can.tx.at(0).second == vreg_ack_frame(0xDF01, 0x8000));
  from_gx(0xFF);
  from_gx(BMS);
  CHECK(r.can.tx.size() == 1);
}

static void test_short_poll_interval() {
  Rig r;
  r.hub.set_vreg_poll_interval(1000);
  for (int i = 0; i < 40; i++) r.hub.add_poll_register(0x1000 + i);
  r.run(1000);
  for (int i = 0; i < 10; i++) {
    r.hub.update();
    r.run(1000);
  }
  std::map<uint16_t, int> requested;
  for (auto &f : r.can.tx)
    if (pgn_from_can_id(f.first) == PGN_VREG) requested[le16(f.second, 4)]++;
  CHECK(requested.size() == 41);  // 40 + device state
}

static void test_write_target() {
  // String write interrupted by the BMS going offline: the rest is not sent later
  Rig r;
  r.run(1000);
  CHECK(r.hub.write_vreg_string(0x2161, "Orion XS2"));
  test_millis += 31000;
  r.hub.loop();  // sends one frame, then offline
  CHECK(!r.hub.is_bms_online());
  r.can.tx.clear();
  r.seen = 0;
  r.run(1000);
  for (auto &f : r.can.tx) CHECK(pgn_from_can_id(f.first) != PGN_VREG_FP);

  // No writes to an auto-discovered device
  Rig a(false);
  a.run(1000);
  CHECK(a.hub.is_bms_online());
  size_t n = a.can.tx.size();
  CHECK(!a.hub.write_vreg(0x1000, 200, 2));
  CHECK(!a.hub.write_vreg_bits(0x2103, 1, true));
  CHECK(!a.hub.write_vreg_string(0x2161, "X"));
  a.run(200);
  CHECK(a.can.tx.size() == n);
}

static void test_off_value() {
  Rig r;
  VictronVecanVregNumber num;
  num.set_parent(&r.hub);
  num.set_register(0x035C);
  num.set_multiplier(0.01f);
  num.set_add(-273.15f);
  num.set_off_value(-41);
  num.setup();
  r.run(1000);
  r.report(0x035C, 0);
  CHECK(num.state == -41.0f);
  num.set(45);
  r.run(100);
  CHECK(r.regs[0x035C] == 31815);
  CHECK(std::fabs(num.state - 45.0f) < 0.01f);
  num.set(-41);
  r.run(100);
  CHECK(r.regs[0x035C] == 0);
  CHECK(num.state == -41.0f);
}

static void test_send_errors() {
  Rig r;
  r.can.result = canbus::ERROR_FAIL;
  r.run(10000);
  CHECK(r.can.attempts <= 11);  // claim repeated once per second, nothing else
  r.can.result = canbus::ERROR_OK;
  r.run(2000);
  CHECK(pgn_from_can_id(r.can.tx.at(0).first) == PGN_ADDRESS_CLAIM);
  CHECK(r.hub.write_vreg(0x1000, 200, 2));

  VictronVecanVregSwitch s;
  init_switch(r, s, 0x01);
  r.regs[0x2103] = 0;
  r.hub.update();
  r.run(500);
  r.can.result = canbus::ERROR_FAIL;
  CHECK(!r.hub.write_vreg(0x1000, 201, 2));
  CHECK(!r.hub.write_vreg_string(0x2161, "abc"));
  s.set(true);
  r.run(6000);
  r.can.result = canbus::ERROR_OK;
  r.run(3000);
  CHECK(r.writes.empty());  // given up, not written much later
  s.set(true);
  r.run(500);
  CHECK(r.regs[0x2103] == 0x01);
}

int main() {
  test_empty_fuse_name();
  test_nack_for_other_nodes();
  test_short_poll_interval();
  test_write_target();
  test_off_value();
  test_send_errors();
  test_bit_writes();
  test_rejected_keeps_queued();
  test_not_available();
  test_vreg_timeout();
  test_alarm_text();
  std::printf("%d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
