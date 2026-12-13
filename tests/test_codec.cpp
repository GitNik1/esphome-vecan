// Host tests for components/victron_vecan/vecan_codec.h
// Build & run:  g++ -std=c++17 -Wall -Wextra -Werror -I components/victron_vecan tests/test_codec.cpp -o test_codec && ./test_codec

#include "vecan_codec.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace esphome::victron_vecan;

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond)                                                     \
  do {                                                                  \
    g_checks++;                                                         \
    if (!(cond)) {                                                      \
      g_failed++;                                                       \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
    }                                                                   \
  } while (0)

#define CHECK_NEAR(a, b) CHECK(std::fabs((double) (a) - (double) (b)) < 1e-4)

using Bytes = std::vector<uint8_t>;

// ---------------------------------------------------------------------------

static void test_little_endian() {
  Bytes d = {0x34, 0x12, 0x78, 0x56, 0xFE, 0xFF};
  CHECK(le16(d, 0) == 0x1234);
  CHECK(le32(d, 0) == 0x56781234);
  CHECK(le16s(d, 4) == -2);
}

static void test_can_ids() {
  // PDU2 (PF >= 240): PS is part of the PGN, no destination
  uint32_t id = make_can_id(6, 127508, 0xFF, 0x29);
  CHECK(id == 0x19F21429);
  CHECK(pgn_from_can_id(id) == 127508);
  CHECK(src_from_can_id(id) == 0x29);
  CHECK(dest_from_can_id(id) == 0xFF);

  // PDU1 (PF < 240): PS is the destination
  id = make_can_id(7, 61184, 0x29, 0x40);  // VREG to the BMS
  CHECK(id == 0x1CEF2940);                 // same as the hand-made frames in the camper-c1 config
  CHECK(pgn_from_can_id(id) == 61184);
  CHECK(dest_from_can_id(id) == 0x29);

  id = make_can_id(6, 59904, 0x29, 0x40);  // ISO request
  CHECK(id == 0x18EA2940);
  CHECK(pgn_from_can_id(id) == 59904);

  id = make_can_id(6, 60928, 0xFF, 0x40);  // address claim, global
  CHECK(id == 0x18EEFF40);
  CHECK(pgn_from_can_id(id) == 60928);

  id = make_can_id(7, 126720, 0xFF, 0x29);  // VREG fast packet, DP bit set
  CHECK(pgn_from_can_id(id) == 126720);
  CHECK(dest_from_can_id(id) == 0xFF);
}

static void test_vreg_values() {
  // 0x0305 cumulative Ah = 4950 (0.1 Ah) as seen on the Lynx Smart BMS
  Bytes ah = {0x66, 0x99, 0x05, 0x03, 0x56, 0x13, 0x00, 0x00};
  CHECK_NEAR(decode_vreg_value(ah, VREG_SN32) * 0.1f, 495.0f);

  // un16 uses only bytes 4-5, even if bytes 6-7 are set
  Bytes soc = {0x66, 0x99, 0xFF, 0x0F, 0x9A, 0x17, 0xAB, 0xCD};
  CHECK_NEAR(decode_vreg_value(soc, VREG_UN16), 6042.0f);

  // "not available" markers
  Bytes na16 = {0x66, 0x99, 0x00, 0x00, 0xFF, 0xFF, 0, 0};
  CHECK(std::isnan(decode_vreg_value(na16, VREG_UN16)));
  Bytes na_sn16 = {0x66, 0x99, 0x00, 0x00, 0xFF, 0x7F, 0, 0};
  CHECK(std::isnan(decode_vreg_value(na_sn16, VREG_SN16)));
  Bytes na8 = {0x66, 0x99, 0x00, 0x00, 0xFF, 0, 0, 0};
  CHECK(std::isnan(decode_vreg_value(na8, VREG_UN8)));
  Bytes na_sn32 = {0x66, 0x99, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x7F};
  CHECK(std::isnan(decode_vreg_value(na_sn32, VREG_SN32)));

  // signed
  Bytes neg = {0x66, 0x99, 0x00, 0x00, 0xFE, 0xFF, 0xFF, 0xFF};
  CHECK_NEAR(decode_vreg_value(neg, VREG_SN32), -2.0f);
  CHECK_NEAR(decode_vreg_value(neg, VREG_SN16), -2.0f);

  // value_offset: 0x0385 min at 0, max at 2
  Bytes cells = {0x66, 0x99, 0x85, 0x03, 0x4A, 0x01, 0x4C, 0x01};
  CHECK_NEAR(decode_vreg_value(cells, VREG_UN16, 0) * 0.01f, 3.30f);
  CHECK_NEAR(decode_vreg_value(cells, VREG_UN16, 2) * 0.01f, 3.32f);

  // too short
  Bytes shrt = {0x66, 0x99, 0x00, 0x00, 0x01};
  CHECK(std::isnan(decode_vreg_value(shrt, VREG_UN16)));
  CHECK_NEAR(decode_vreg_value(shrt, VREG_UN8), 1.0f);
  CHECK(std::isnan(decode_vreg_value(cells, VREG_UN16, 4)));
}

static void test_vreg_frames() {
  Bytes req = vreg_request_frame(0x0385);
  CHECK((req == Bytes{0x66, 0x99, 0x01, 0x00, 0x85, 0x03, 0xFF, 0xFF}));
  Bytes wr = vreg_write_frame(0x034F, 2, 1);
  CHECK((wr == Bytes{0x66, 0x99, 0x4F, 0x03, 0x02, 0x00, 0x00, 0x00}));
  Bytes wr16 = vreg_write_frame(0x1000, 200, 2);
  CHECK((wr16 == Bytes{0x66, 0x99, 0x00, 0x10, 0xC8, 0x00, 0x00, 0x00}));
  CHECK(vreg_type_size(VREG_UN8) == 1);
  CHECK(vreg_type_size(VREG_SN16) == 2);
  CHECK(vreg_type_size(VREG_SN32) == 4);
}

static void test_rx_tracker() {
  VregRxTracker t;
  CHECK(!t.is_fresh(0x0FFF, 1000, 10000));  // never received
  t.record(0x0FFF, 1000);
  CHECK(t.is_fresh(0x0FFF, 1000, 10000));
  CHECK(t.is_fresh(0x0FFF, 10999, 10000));
  CHECK(!t.is_fresh(0x0FFF, 11000, 10000));  // window elapsed
  CHECK(!t.is_fresh(0x0305, 2000, 10000));   // other register
  // millis() wrap-around
  t.record(0x0308, 0xFFFFF000u);
  CHECK(t.is_fresh(0x0308, 0x00000100u, 10000));   // 0x1100 ms later
  CHECK(!t.is_fresh(0x0308, 0x00002800u, 10000));  // 0x3800 ms later
  t.clear();
  CHECK(!t.is_fresh(0x0FFF, 1000, 10000));
}

static void test_iso() {
  Bytes r = iso_request_frame(126996);
  CHECK((r == Bytes{0x14, 0xF0, 0x01}));
  CHECK(iso_requested_pgn(r) == 126996);
  CHECK(iso_requested_pgn(Bytes{0x00}) == 0);

  IsoName n;
  n.identity = 0x12345;
  n.manufacturer = 2046;
  n.function = 130;
  n.device_class = 120;
  n.industry_group = 4;
  n.arbitrary_address = true;
  uint64_t name = encode_iso_name(n);
  CHECK((name & 0x1FFFFF) == 0x12345);
  CHECK(((name >> 21) & 0x7FF) == 2046);
  CHECK(((name >> 40) & 0xFF) == 130);
  CHECK(((name >> 49) & 0x7F) == 120);
  CHECK(((name >> 60) & 0x07) == 4);
  CHECK((name >> 63) == 1);
  CHECK(iso_name_from_frame(iso_name_frame(name)) == name);
  // a lower identity gives a lower (= winning) NAME
  IsoName m = n;
  m.identity = 0x00001;
  CHECK(encode_iso_name(m) < name);
}

static void test_strings() {
  Bytes d(40, 0);
  const char *model = "Lynx Smart BMS 500";
  for (size_t i = 0; model[i]; i++) d[4 + i] = (uint8_t) model[i];
  CHECK(n2k_string(d, 4, 32) == "Lynx Smart BMS 500");

  Bytes pad = {'A', 'B', ' ', '@', 0xFF, 0xFF};
  CHECK(n2k_string(pad, 0, 6) == "AB");
  Bytes empty = {0xFF, 0xFF, '@'};
  CHECK(n2k_string(empty, 0, 3) == "");
  CHECK(n2k_string(pad, 4, 10) == "");  // out of range
}

static void test_battery_status() {
  // instance 0, 13.30 V, -4.3 A, 298.15 K (25 C), SID
  Bytes d = {0x00, 0x32, 0x05, 0xD5, 0xFF, 0x77, 0x74, 0x01};
  BatteryStatus bs;
  CHECK(decode_battery_status(d, bs));
  CHECK_NEAR(bs.voltage, 13.30f);
  CHECK_NEAR(bs.current, -4.3f);
  CHECK(std::fabs(bs.temperature_c - 25.0f) < 0.01f);

  Bytes na = {0x00, 0x32, 0x05, 0x2B, 0x00, 0xFF, 0xFF, 0x01};
  CHECK(decode_battery_status(na, bs));
  CHECK_NEAR(bs.current, 4.3f);
  CHECK(std::isnan(bs.temperature_c));  // as the Lynx Smart BMS sends it

  BatteryStatus x;
  CHECK(!decode_battery_status(Bytes{0x00, 0x01}, x));
}

static void test_dc_detailed_status() {
  // SID, instance, DC type 0, SoC 58 %, SoH 100 %, time 0xFFFF (charging), ripple, capacity
  Bytes d = {0x01, 0x00, 0x00, 0x3A, 0x64, 0xFF, 0xFF, 0x10, 0x00, 0xC8, 0x00};
  DcDetailedStatus dc;
  CHECK(decode_dc_detailed_status(d, dc));
  CHECK_NEAR(dc.soc, 58.0f);
  CHECK(std::isnan(dc.time_remaining_min));
  // the old, wrong decoding read bytes 2-3 x 0.004 = 59.392 %
  CHECK(std::fabs(dc.soc - 59.392f) > 1.0f);

  Bytes t = {0x01, 0x00, 0x00, 0xFF, 0x64, 0x2C, 0x01, 0, 0, 0, 0};
  CHECK(decode_dc_detailed_status(t, dc));
  CHECK(std::isnan(dc.soc));
  CHECK_NEAR(dc.time_remaining_min, 300.0f);
}

static void test_switch_bank() {
  SwitchBank sb;
  // contactor on (01), alarm off (00), low off (00), high unavailable (11)
  CHECK(decode_switch_bank(Bytes{0x00, 0xC1}, sb));
  CHECK(sb.contactor);
  CHECK(!sb.alarm);
  CHECK(!sb.low_voltage);
  CHECK(!sb.high_voltage);
  CHECK(decode_switch_bank(Bytes{0x00, 0x54}, sb));  // 01 01 01 00
  CHECK(!sb.contactor);
  CHECK(sb.alarm && sb.low_voltage && sb.high_voltage);
  CHECK(!decode_switch_bank(Bytes{0x00}, sb));
}

// Splits a payload into NMEA2000 fast-packet frames with sequence `seq`.
static std::vector<Bytes> fast_packet_frames(const Bytes &payload, uint8_t seq) {
  std::vector<Bytes> frames;
  Bytes f0 = {(uint8_t) (seq << 5), (uint8_t) payload.size()};
  for (size_t i = 0; i < 6; i++) f0.push_back(i < payload.size() ? payload[i] : 0xFF);
  frames.push_back(f0);
  size_t pos = 6;
  uint8_t counter = 1;
  while (pos < payload.size()) {
    Bytes f = {(uint8_t) ((seq << 5) | counter++)};
    for (size_t i = 0; i < 7; i++, pos++) f.push_back(pos < payload.size() ? payload[pos] : 0xFF);
    frames.push_back(f);
  }
  return frames;
}

static void test_fast_packet() {
  // 134-byte product info = 20 frames
  Bytes payload(134);
  for (size_t i = 0; i < payload.size(); i++) payload[i] = (uint8_t) i;
  auto frames = fast_packet_frames(payload, 3);
  CHECK(frames.size() == 20);

  FastPacketAssembler fp;
  Bytes out;
  for (size_t i = 0; i < frames.size(); i++) {
    bool done = fp.add(1, frames[i], out);
    CHECK(done == (i == frames.size() - 1));
  }
  CHECK(out == payload);

  // 11-byte DC status = 2 frames
  Bytes dc = {1, 0, 0, 58, 100, 0xFF, 0xFF, 0x10, 0x00, 0xC8, 0x00};
  auto dcf = fast_packet_frames(dc, 0);
  CHECK(dcf.size() == 2);
  CHECK(!fp.add(2, dcf[0], out));
  CHECK(fp.add(2, dcf[1], out));
  CHECK(out == dc);

  // payload that fits frame 0
  Bytes small = {1, 2, 3};
  auto sf = fast_packet_frames(small, 1);
  CHECK(fp.add(3, sf[0], out));
  CHECK(out == small);

  // lost frame: the packet is dropped, nothing is emitted
  CHECK(!fp.add(4, frames[0], out));
  CHECK(!fp.add(4, frames[1], out));
  CHECK(!fp.add(4, frames[3], out));  // frame 2 missing
  for (size_t i = 4; i < frames.size(); i++) CHECK(!fp.add(4, frames[i], out));

  // two streams interleaved (different keys) both complete
  auto a = fast_packet_frames(dc, 2);
  auto b = fast_packet_frames(dc, 5);
  CHECK(!fp.add(10, a[0], out));
  CHECK(!fp.add(11, b[0], out));
  CHECK(fp.add(10, a[1], out));
  CHECK(fp.add(11, b[1], out));

  // new sequence restarts the packet
  auto s1 = fast_packet_frames(payload, 1);
  auto s2 = fast_packet_frames(payload, 2);
  CHECK(!fp.add(12, s1[0], out));
  CHECK(!fp.add(12, s1[1], out));
  bool done = false;
  for (auto &f : s2) done = fp.add(12, f, out);
  CHECK(done);
  CHECK(out == payload);

  // continuation without start, and counter beyond the announced length
  CHECK(!fp.add(13, frames[5], out));
  Bytes too_far = {(uint8_t) ((3 << 5) | 25), 1, 2, 3, 4, 5, 6, 7};
  CHECK(!fp.add(1, frames[0], out));
  CHECK(!fp.add(1, too_far, out));
}

int main() {
  test_little_endian();
  test_can_ids();
  test_vreg_values();
  test_vreg_frames();
  test_rx_tracker();
  test_iso();
  test_strings();
  test_battery_status();
  test_dc_detailed_status();
  test_switch_bank();
  test_fast_packet();
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
