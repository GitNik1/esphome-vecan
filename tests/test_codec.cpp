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
  CHECK(id == 0x1CEF2940);                 // VREG from 0x40 to a BMS at 0x29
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

// Short fuse names arrive as 5 byte (1 character) or 4 byte (empty name) fast packets
static void test_short_vreg_strings() {
  Bytes one = {0x66, 0x99, 0x62, 0x21, 'X'};
  CHECK(vreg_has_header(one));
  CHECK(n2k_string(one, 4, one.size() - 4) == "X");
  CHECK(vreg_has_header(Bytes{0x66, 0x99, 0x62, 0x21}));
  CHECK(!vreg_has_header(Bytes{0x66, 0x99, 0x62}));
  CHECK(!vreg_has_header(Bytes{0x00, 0x99, 0x62, 0x21}));
}

static void test_expired_and_hex() {
  VregRxTracker t;
  t.record(1, 0xFFFFFF00u);  // millis() wrap-around
  t.record(2, 500);
  CHECK(t.take_expired(600, 1000).empty());
  CHECK(t.take_expired(1000, 1000) == std::vector<uint16_t>{1});
  CHECK(t.take_expired(1000, 1000).empty());  // reported once
  CHECK(format_hex32(0x05551555) == "0x05551555");
  CHECK(format_hex32(0) == "0x00000000");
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

  // same sender, several packets interleaved with different sequence ids (Lynx
  // answer to VREQ 0x0100/0xFF00): every packet completes
  Bytes t1(24), t2(18);
  for (size_t i = 0; i < t1.size(); i++) t1[i] = (uint8_t) (0x40 + i);
  for (size_t i = 0; i < t2.size(); i++) t2[i] = (uint8_t) (0x80 + i);
  auto p5 = fast_packet_frames(t1, 5);
  auto p6 = fast_packet_frames(t2, 6);
  CHECK(p5.size() == 4 && p6.size() == 3);
  Bytes o5, o6;
  bool d5 = false, d6 = false;
  for (size_t i = 0; i < 4; i++) {
    if (i < p6.size() && fp.add(20, p6[i], out)) { d6 = true; o6 = out; }
    if (fp.add(20, p5[i], out)) { d5 = true; o5 = out; }
  }
  CHECK(d5 && o5 == t1);
  CHECK(d6 && o6 == t2);

  // continuation without start, and counter beyond the announced length
  CHECK(!fp.add(13, frames[5], out));
  Bytes too_far = {(uint8_t) ((3 << 5) | 25), 1, 2, 3, 4, 5, 6, 7};
  CHECK(!fp.add(1, frames[0], out));
  CHECK(!fp.add(1, too_far, out));
}

// Examples from VE.Can-registers-public.pdf, register 0x0102
static void test_firmware_version() {
  CHECK(format_firmware_version(0x000000) == "v0.00");
  CHECK(format_firmware_version(0x000001) == "v0.01");
  CHECK(format_firmware_version(0x000201) == "v2.01");
  CHECK(format_firmware_version(0x00C201) == "vC2.01");
  CHECK(format_firmware_version(0x030201) == "v3.02-beta-01");
  CHECK(format_firmware_version(0x0302FF) == "v3.02");
  CHECK(format_firmware_version(0xFFFFFF).empty());
}

static void test_vack_codes() {
  CHECK(std::string(vack_code_text(0x0000)) == "ACK");
  CHECK(std::string(vack_code_text(0x8000)) == "VREG not supported");
  CHECK(std::string(vack_code_text(0x8001)) == "VREG not supported");  // low byte = extra info
  CHECK(std::string(vack_code_text(0x8100)) == "request not supported");
  CHECK(std::string(vack_code_text(0x8200)) == "command not supported");
  CHECK(std::string(vack_code_text(0x8300)) == "invalid value / not allowed");
  CHECK(std::string(vack_code_text(0x8500)).find("broadcast NACK") == 0);
  CHECK(std::string(vack_code_text(0xC001)) == "register specific error");
  // A command without payload is padded to 8 bytes
  Bytes f = vreg_write_frame(0x1030, 0, 0);
  CHECK((f == Bytes{0x66, 0x99, 0x30, 0x10, 0, 0, 0, 0}));
}

static void test_group_plan() {
  // Full history block 0x0300..0x0311 (18 registers) -> one request 0x0300/0xFFE0
  std::vector<uint16_t> hist;
  for (uint16_t r = 0x0300; r <= 0x0311; r++) hist.push_back(r);
  auto plan = plan_vreg_groups(hist);
  CHECK(plan.size() == 1);
  CHECK(plan[0].base == 0x0300 && plan[0].mask == 0xFFE0 && plan[0].members.size() == 18);

  // Sparse registers stay single requests
  plan = plan_vreg_groups({0x0201, 0x0FFF, 0x2100, 0xEDEC});
  CHECK(plan.size() == 4);
  for (auto &g : plan) CHECK(g.mask == 0xFFFF && g.members.size() == 1);

  // Pair inside a small block, duplicates removed, unsorted input
  plan = plan_vreg_groups({0x0391, 0x0390, 0x0393, 0x0392, 0x0390, 0x0201});
  CHECK(plan.size() == 2);
  CHECK(plan[0].base == 0x0201 && plan[0].mask == 0xFFFF);
  // 4 of 32 (0x0380/0xFFE0) is below a quarter, 4 of 16 is enough
  CHECK(plan[1].base == 0x0390 && plan[1].mask == 0xFFF0 && plan[1].members.size() == 4);
}

static void test_group_frames() {
  Bytes f = vreg_request_frame(0x0300, 0xFFE0);
  CHECK((f == Bytes{0x66, 0x99, 0x01, 0x00, 0x00, 0x03, 0xE0, 0xFF}));
  CHECK(vreg_request_frame(0x0201) == vreg_request_frame(0x0201, 0xFFFF));

  VregRxTracker t;
  t.record(0x0300, 1000);
  CHECK(t.received_since(0x0300, 900, 1500));
  CHECK(t.received_since(0x0300, 1000, 1500));
  CHECK(!t.received_since(0x0300, 1100, 1500));
  CHECK(!t.received_since(0x0301, 0, 1500));
  t.record(0x0302, 0xFFFFFFF0u);  // millis() wrap
  CHECK(t.received_since(0x0302, 0xFFFFFF00u, 0x10));
}

// Codes as a GX shows them for a Lynx Smart BMS (remote console, 2026-12-15)
static void test_lynx_error() {
  CHECK(format_lynx_error(0) == "#0 No error");
  CHECK(format_lynx_error(25) == "#25 Pre-charge error");
  CHECK(format_lynx_error(26) == "#26 Safety contactor error");
  CHECK(format_lynx_error(27) == "#27 Over-current on external output");
  CHECK(format_lynx_error(17) == "#17");  // bits 17-21 are not used in the list
  CHECK(format_lynx_error(255) == "#255");
  CHECK(lynx_error_text(30) == nullptr);
}

static void test_product_info_tx() {
  Bytes p = product_info_payload(2100, 1, "ESPHome victron_vecan", "2026.11.3", "camper-c1", "28372F9D8390", 0, 1);
  CHECK(p.size() == PRODUCT_INFO_LEN);
  CHECK(le16(p, 0) == 2100);
  CHECK(le16(p, 2) == 1);
  CHECK(n2k_string(p, 4, 32) == "ESPHome victron_vecan");
  CHECK(n2k_string(p, 36, 32) == "2026.11.3");
  CHECK(n2k_string(p, 68, 32) == "camper-c1");
  CHECK(n2k_string(p, 100, 32) == "28372F9D8390");
  CHECK(p[25] == 0xFF);  // padding after the model id
  CHECK(p[132] == 0 && p[133] == 1);
  // a long string is cut at 32 bytes
  Bytes q = product_info_payload(0, 0, std::string(40, 'x'), "", "", "", 0, 0);
  CHECK(n2k_string(q, 4, 32) == std::string(32, 'x'));

  // 134 bytes: 6 in the first frame + 19 x 7 = 139 >= 134 -> 20 frames
  auto frames = fast_packet_frames(p, 5);
  CHECK(frames.size() == 20);
  CHECK(frames[0][0] == (5 << 5) && frames[0][1] == 134);
  CHECK(frames[1][0] == ((5 << 5) | 1));
  CHECK(frames[19][0] == ((5 << 5) | 19));
  for (auto &f : frames) CHECK(f.size() == 8);
  CHECK(frames[19][7] == 0xFF);  // padding of the last frame

  // round trip through the receiver
  FastPacketAssembler fp;
  Bytes out;
  bool done = false;
  for (auto &f : frames) done = fp.add(1, f, out);
  CHECK(done);
  CHECK(out == p);

  // short payload fits in one frame
  auto one = fast_packet_frames(Bytes{1, 2, 3}, 0);
  CHECK(one.size() == 1);
  CHECK((one[0] == Bytes{0x00, 3, 1, 2, 3, 0xFF, 0xFF, 0xFF}));
}

static void test_vreg_frame_text() {
  CHECK(vreg_frame_text(Bytes{0x66, 0x99, 0x01, 0x00, 0x07, 0x21, 0xFF, 0xFF}) == "VREQ 0x2107/0xFFFF");
  CHECK(vreg_frame_text(Bytes{0x66, 0x99, 0x02, 0x00, 0x70, 0x03, 0x01, 0x80}) == "VACK 0x0370 0x8001");
  CHECK(vreg_frame_text(Bytes{0x66, 0x99, 0xFF, 0x0F, 0x8C, 0x19, 0x00, 0x00}) == "VREG 0x0FFF: 8C 19 00 00");
  CHECK(vreg_frame_text(Bytes{0x66, 0x99, 0x0B, 0x01}) == "VREG 0x010B:");
  CHECK(vreg_frame_text(Bytes{0x01, 0x02, 0x03, 0x04}).empty());  // not Victron
  CHECK(vreg_frame_text(Bytes{0x66, 0x99}).empty());              // too short
}

// Values seen on a Lynx Smart BMS next to a GX (capture 2026-12-15)
static void test_state_texts() {
  CHECK(std::string(lynx_bms_state_text(9)) == "Running");
  CHECK(std::string(lynx_bms_state_text(0)) == "Initializing");
  CHECK(std::string(lynx_bms_state_text(8)) == "Initializing");
  CHECK(std::string(lynx_bms_state_text(12)) == "Shutting Down");
  CHECK(lynx_bms_state_text(13) == nullptr);
  CHECK(std::string(device_mode_text(3)) == "On");
  CHECK(std::string(device_mode_text(4)) == "Off");
  CHECK(device_mode_text(0) == nullptr);
  // consumed Ah 0xEEFF = 18 FD FF FF -> -744 x 0.1 Ah = -74.4 Ah
  CHECK_NEAR(decode_vreg_value(Bytes{0x66, 0x99, 0xFF, 0xEE, 0x18, 0xFD, 0xFF, 0xFF}, VREG_SN32) * 0.1f, -74.4f);
}

static void test_vreg_nack() {
  uint16_t reg = 0;
  // GX asks for 0xDF01 (capture 2026-12-16): NACK names 0xDF01
  CHECK(vreg_needs_nack(Bytes{0x66, 0x99, 0x01, 0x00, 0x01, 0xDF, 0xFF, 0xFF}, reg));
  CHECK(reg == 0xDF01);
  CHECK((vreg_ack_frame(reg, VREG_ERR_NOT_SUPPORTED) == Bytes{0x66, 0x99, 0x02, 0x00, 0x01, 0xDF, 0x00, 0x80}));
  // a write (command) to us: NACK names the register itself
  CHECK(vreg_needs_nack(Bytes{0x66, 0x99, 0x00, 0x10, 0xC8, 0x00, 0x00, 0x00}, reg));
  CHECK(reg == 0x1000);
  // a VACK, a foreign manufacturer, a short frame: no answer
  CHECK(!vreg_needs_nack(Bytes{0x66, 0x99, 0x02, 0x00, 0x04, 0x01, 0x00, 0x80}, reg));
  CHECK(!vreg_needs_nack(Bytes{0x11, 0x22, 0x01, 0x00, 0x01, 0xDF, 0xFF, 0xFF}, reg));
  CHECK(!vreg_needs_nack(Bytes{0x66, 0x99, 0x01, 0x00, 0x01}, reg));
}

// Lynx error history (0x2110 + 0x2115-0x2118), values from the register scan 2026-12-16
static void test_error_history() {
  CHECK(format_age(45) == "45 s");
  CHECK(format_age(720) == "12 min");
  CHECK(format_age(5 * 3600 + 180) == "5 h 3 min");
  CHECK(format_age(263 * 86400 + 16 * 3600 + 59) == "263 d 16 h");
  // error 1: #25 at uptime 0x07E0C5, current uptime 0x015CF486
  CHECK(format_lynx_error_history(25, 0x07E0C5, 0x015CF486) == "#25 Pre-charge error, 258 d 17 h ago");
  // errors 3/4: no time stamp
  CHECK(format_lynx_error_history(26, 0xFFFFFFFF, 0x015CF486) == "#26 Safety contactor error");
  // uptime not known yet, or the BMS restarted after the error
  CHECK(format_lynx_error_history(25, 0x07E0C5, 0xFFFFFFFF) == "#25 Pre-charge error");
  CHECK(format_lynx_error_history(25, 0x07E0C5, 100) == "#25 Pre-charge error");
  CHECK(format_lynx_error_history(0, 0, 100) == "#0 No error");
}

// Lynx settings bit field 0x2103 (bit 0 pre-alarm, 1 alarm relay continuous, 3 discharge limit, 7 direction)
static void test_set_bits() {
  CHECK(set_bits(0x00, 0x01, true) == 0x01);
  CHECK(set_bits(0x89, 0x08, false) == 0x81);
  CHECK(set_bits(0x81, 0x02, true) == 0x83);
  CHECK(set_bits(0x80, 0x80, false) == 0x00);
}

// String writes as captured from a GX (docs/VREG.md "Remaining settings")
static void test_string_write() {
  CHECK(vreg_string_fits_single_frame("AUX2"));
  CHECK(!vreg_string_fits_single_frame("Orion XS2"));
  CHECK(vreg_string_single_frame(0x2162, "AUX2") == Bytes({0x66, 0x99, 0x62, 0x21, 0x41, 0x55, 0x58, 0x32}));
  CHECK(vreg_string_single_frame(0x2162, "AUX") == Bytes({0x66, 0x99, 0x62, 0x21, 0x41, 0x55, 0x58, 0x00}));
  CHECK(vreg_string_single_frame(0x2163, "") == Bytes({0x66, 0x99, 0x63, 0x21, 0x00, 0x00, 0x00, 0x00}));
  auto frames = fast_packet_frames(vreg_string_payload(0x2161, "Orion XS2"), 1);
  CHECK(frames.size() == 2);
  CHECK(frames[0] == Bytes({0x20, 0x0D, 0x66, 0x99, 0x61, 0x21, 0x4F, 0x72}));
  CHECK(frames[1] == Bytes({0x21, 0x69, 0x6F, 0x6E, 0x20, 0x58, 0x53, 0x32}));
}

// Lynx status fields, values from the low SoC alarm test 2026-12-17
static void test_field_match() {
  const uint32_t ok = 0x05551555, low_soc = 0x05552955;
  CHECK(!field_match(ok, 0, 2, 2, true));         // no alarm field active
  CHECK(field_match(low_soc, 0, 2, 2, true));     // any alarm
  CHECK(field_match(low_soc, 10, 2, 2, false));   // field 5
  CHECK(field_match(low_soc, 12, 2, 2, false));   // field 6
  CHECK(!field_match(low_soc, 8, 2, 2, false));   // field 4 stays OK
  CHECK(field_match(0x06000080, 25, 1, 1, false)); // plain bit: allowed to charge
  CHECK(!field_match(0x06000080, 21, 1, 1, false));
  CHECK(field_match(0x06200080, 21, 1, 1, false)); // low SoC warning
  // 0x2152 fuse states: 0xAA all in use, 0x6A fuse 4 not in use
  CHECK(field_match(0xAA, 7, 1, 1, false));
  CHECK(!field_match(0x6A, 7, 1, 1, false));
  CHECK(!field_match(0xAA, 6, 2, 3, false));       // fuse 4 not blown
  CHECK(field_match(0xEA, 6, 2, 3, false));        // fuse 4 = 11
}

int main() {
  test_error_history();
  test_field_match();
  test_string_write();
  test_set_bits();
  test_vreg_nack();
  test_state_texts();
  test_vreg_frame_text();
  test_product_info_tx();
  test_lynx_error();
  test_group_plan();
  test_group_frames();
  test_firmware_version();
  test_vack_codes();
  test_little_endian();
  test_can_ids();
  test_vreg_values();
  test_vreg_frames();
  test_rx_tracker();
  test_iso();
  test_strings();
  test_short_vreg_strings();
  test_expired_and_hex();
  test_battery_status();
  test_dc_detailed_status();
  test_switch_bank();
  test_fast_packet();
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
