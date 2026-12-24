# VE.Can VREG protocol

VREGs (Victron registers) are Victron's proprietary registers for values that standard NMEA 2000
PGNs do not cover. They use **PGN 0xEF00 (61184)**, addressed or broadcast.

---

## Frame format

All multi-byte values are **little endian**.

According to *VE.Can-registers-public.pdf* every VREG frame has the same layout:
`0x66 0x99 regId.L regId.H data data data data`. Requests and acknowledgements are VREGs
themselves: `0x0001` = Victron request, `0x0002` = ack/NACK.

### Request (8 bytes)

| Byte | Value | Meaning |
|------|-------|---------|
| 0    | `0x66` | Victron manufacturer code (low) |
| 1    | `0x99` | Victron manufacturer code (high) |
| 2–3  | `0x01 0x00` | regId `0x0001` = Victron request |
| 4    | `vreg & 0xFF` | requested register, low byte |
| 5    | `vreg >> 8` | requested register, high byte |
| 6–7  | `0xFF 0xFF` | mask `0xFFFF` = exactly this register |

### Response (8 bytes, broadcast)

| Byte | Value | Meaning |
|------|-------|---------|
| 0    | `0x66` | manufacturer code low |
| 1    | `0x99` | manufacturer code high |
| 2    | `vreg & 0xFF` | register ID low |
| 3    | `vreg >> 8`   | register ID high |
| 4–7  | data          | little endian, length/type depends on the register (un16 uses bytes 4–5 only) |

### Writing a register

`0x66 0x99 regL regH value…` addressed to the device (never broadcast), unused bytes `0x00`.
The device answers with a broadcast of the new value, or with a NACK to the sender.

### Long values (fast packet)

Registers with more than 4 data bytes (e.g. `0x010B` model name, string32) arrive as NMEA 2000
fast packets on **PGN 0x1EF00 (126720)**, or 0x1EFFF when broadcast — same layout
`0x66 0x99 regL regH data…`, just longer (up to 219 bytes). The component reassembles them and
handles them like single-frame responses.

### Commands without payload

Some registers are write-only commands without data (`0x1029` zero current, `0x102C` synchronize,
`0x1030` clear history, `0x031F` acknowledge alarm, `0x0004` restore defaults). They are written like
a value, addressed to the device, with the data bytes padded with `0x00`:
`0x66 0x99 regL regH 0x00 0x00 0x00 0x00`. The `button` platform sends them.

### VACK / NACK

`0x66 0x99 0x02 0x00 regL regH codeL codeH` — regId `0x0002`, bytes 4–5 = register, bytes 6–7 =
code. The high byte carries the meaning, the low byte optional extra information:

| High byte | Meaning |
|---|---|
| `0x00` | ACK |
| `0x01`–`0x3F` | common ACKs |
| `0x40`–`0x7F` | register specific ACKs |
| `0x80` | VREG not supported |
| `0x81` | request not supported |
| `0x82` | command not supported |
| `0x83` | invalid value / not allowed (e.g. out of range) |
| `0x85` | `0x8500`: broadcast NACK — the device could not send a NACK (out of resources) |
| `0x86` | VE.Bus: system cannot be controlled, another panel controls it |
| `0xC0`–`0xFF` | register specific errors (e.g. `0xC001`) |

NACKs are only sent for destination specific requests, never for broadcast requests. The component
drops a register rejected with `0x80xx` from polling and logs every VACK with its meaning. A Lynx
Smart BMS answers a write to `0x010E` (identify) with `0x8102` although it reads the register fine,
so other codes must not stop polling.

### Requests with a mask

VREQ (`0x0001`) carries a register and a mask: every register whose id AND mask equals the requested
id is sent. `0xFFFF` requests exactly one register, `0xFF00` with `0x0300` a whole page. Example,
history `0x0300`–`0x031F` with one frame:

```
0x1CEF<bms><own>  66 99 01 00 00 03 E0 FF
```

With `group_requests: true` the component plans such blocks itself (aligned blocks of 2–32
registers, at least a quarter of them wanted). Rules from the document that matter here: a device
answers every matching register it supports and stays silent about the others; it NACKs a
destination specific group request only when **no** register matches (`0x8000`, bytes 4–5 = the
requested base id). The component therefore requests members missing from a group answer once on
their own, and splits a group that gets a NACK or no answer twice.

---

## CAN IDs

VE.Can uses **29-bit extended CAN IDs** (J1939 scheme).

```
Request to a device:  0x1CEF0000 | (dest_addr << 8) | src_addr
Request broadcast:    0x1CEFFF00 | src_addr
Response:             0x1CEF<dest><src>   (dest = 0xFF for broadcast values)
```

Receive filter for all VREG responses:
- **Mask:**    `0x1FFFFF00`
- **Pattern:** `0x1CEFFF00`

The own address (`src_addr`) must be unique on the bus. The component claims it with an ISO address
claim (PGN 60928) before sending anything else, default `0x40`, and moves to a free address on
conflicts.

---

## Known register IDs

### Device-independent registers

| Register | Hex    | Type  | Unit | Description |
|----------|--------|-------|------|-------------|
| Product id | `0x0100` | un8 + un16 + un8 | — | identifier (0 = the device itself), Victron product id, flags |
| Firmware version | `0x0102` | un8 + un24 | BCD | identifier + version: `0x0302FF` = v3.02, `0x030201` = v3.02-beta-01, `0x000201` = v2.01 |
| Serial number | `0x010A` | string32 | — | serial number (fast packet) |
| Model name | `0x010B` | string32 | — | model name (fast packet) |
| Identify | `0x010E` | un8 | — | 1 = identification mode (blink/beep) |
| Uptime | `0x0120` | un32 | s | time since boot |
| Restore defaults | `0x0004` | — | — | command, all settings to default except the network address |
| Device state | `0x0201` | un8 | — | device state (0 off, 2 fault, 3 bulk, 4 absorption, 5 float, …) |
| Time to go | `0x0FFE` | un16 | min | remaining runtime |
| State of charge | `0x0FFF` | un16 | 0.01 % | 0–10000 = 0–100 % |
| Battery capacity | `0x1000` | un16 | Ah | nominal capacity |
| Charged voltage | `0x1001` | un16 | 0.1 V | charged voltage |
| Charged current … low SoC clear | `0x1002`–`0x1009` | un16 | | battery monitor settings, see README (`number` presets) |
| Zero current / synchronize | `0x1029` / `0x102C` | — | | commands |
| Current offset | `0x1034` | un16 | ADC counts | |
| Clear history | `0x1030` | — | | command |
| Battery temperature | `0xEDEC` | un16 | 0.01 K | |
| DC channel 1 current / power / voltage | `0xED8F` / `0xED8E` / `0xED8D` | sn16 | 0.1 A / 1 W / 0.01 V | broadcast by a Lynx Smart BMS on its own |

### Battery history and cells (public document)

| Register | Hex | Type | Unit | Description |
|----------|-----|------|------|-------------|
| Deepest / last / average discharge | `0x0300`–`0x0302` | sn32 | 0.1 Ah | history |
| Charge cycles / full discharges | `0x0303` / `0x0304` | sn32 | — | history |
| Cumulative Ah drawn | `0x0305` | sn32 | 0.1 Ah | total Ah drawn |
| Minimum / maximum main voltage | `0x0306` / `0x0307` | sn32 | 0.01 V | lowest / highest battery voltage ever |
| Seconds since last full charge | `0x0308` | sn32 | s | |
| Automatic synchronisations | `0x0309` | sn32 | — | |
| Low / high main voltage alarms | `0x030A` / `0x030B` | sn32 | — | number of alarms |
| Low / high auxiliary voltage alarms | `0x030C` / `0x030D` | sn32 | — | number of alarms |
| Minimum / maximum auxiliary voltage | `0x030E` / `0x030F` | sn32 | 0.01 V | |
| Discharged / charged energy | `0x0310` / `0x0311` | un32 | 0.01 kWh | |
| BMS flags | `0x0370` | un32 | — | bit field (charged, charging, alarms, warnings …), Lynx Ion only according to the document |
| BMS state | `0x0371` | un8 | — | 0–8 initializing, 9 running, 10 error, 11 standby, 12 shutting down (Lynx Ion) |
| BMS error flags | `0x0372` | un32 | — | bit field (Lynx Ion) |
| Battery configuration | `0x0380` | 4 × un8 | — | batteries, cells per battery, parallel, series (NG batteries) |
| Cell voltage | `0x0381` | un8+un8+un16 | 0.01 V | single cell (battery, cell, voltage) — Lynx Ion only according to the document |
| Mid-point voltage | `0x0382` | un16 | 0.01 V | |
| Mid-point deviation | `0x0383` | sn16 | 0.1 % | relative to the expected mid-point |
| Cell voltage min/max (non-volatile) | `0x0384` | un16+un16 | 0.01 V | history min/max, `0xFFFF` = n/a |
| Battery min/max cell voltage | `0x0385` | un32 | 0.01 V | live min/max (`VE_REG_BATTERY_MIN_MAX_CELL_VOLTAGE`) |
| Battery min/max cell temperature | `0x0386` | un32 | — | live min/max cell temperature |

`0x0385` only appears in the register list (`reg-info.pdf`) without a byte layout (presumably that of
`0x0384`: bytes 4–5 = min, 6–7 = max). The Lynx Smart BMS rejects it with NACK `0x8001` (test
2026-12-15), so the component has no preset for it; it does not provide cell voltages on VE.Can.

> **Correction:** early versions of this component read `0x0305`/`0x0306` as min/max cell voltage.
> According to the official document these are the history values above (seen on the device:
> "49.5 V" = 495 Ah drawn, "6.19 V" = lowest voltage).

### Alarm and relay settings

| Register | Hex | Type | Unit |
|---|---|---|---|
| Acknowledge alarm | `0x031F` | — | command |
| Low / high voltage alarm set, clear | `0x0320`–`0x0323` | sn16 | 0.01 V |
| Low / high auxiliary voltage alarm set, clear | `0x0324`–`0x0327` | sn16 | 0.01 V |
| Low SoC alarm set, clear | `0x0328` / `0x0329` | un16 | 0.1 % |
| Low / high battery temperature alarm set, clear | `0x032A`–`0x032D` | un16 | 0.01 K |
| High internal temperature alarm set, clear | `0x032E` / `0x032F` | un16 | 0.01 K |
| Fuse blown alarm | `0x0330` | un8 | 0/1 |
| Mid-point alarm set, clear | `0x0331` / `0x0332` | un16 | 0.1 % |
| Relay invert | `0x034D` | un8 | 0/1 |
| Relay minimum on time / off delay | `0x100A` / `0x100B` | un16 | min |
| Low / high voltage relay set, clear | `0x0350`–`0x0353` | sn16 | 0.01 V |
| Low / high auxiliary voltage relay set, clear | `0x0354`–`0x0357` | sn16 | 0.01 V |
| Low SoC relay set, clear | `0x0358` / `0x0359` | un16 | 0.1 % |
| Low / high battery temperature relay set, clear | `0x035A`–`0x035D` | un16 | 0.01 K |
| High internal temperature relay set, clear | `0x035E` / `0x035F` | un16 | 0.01 K |
| Fuse blown relay | `0x0360` | un8 | 0/1 |
| Mid-point relay set, clear | `0x0361` / `0x0362` | un16 | 0.1 % |

An alarm or relay condition is disabled when both its set and clear value are 0.

### MPPT registers

Checked against the public document (version 24); `izak/arduino-victron-canbus` uses the same ids.

| Register | Hex    | Type | Description |
|----------|--------|------|-------------|
| Yield today | `0xEDD3` | un32 | 0.01 kWh |
| Max power today | `0xEDD2` | un32 | W |
| Yield yesterday | `0xEDD1` | un32 | 0.01 kWh |
| Max power yesterday | `0xEDD0` | un32 | W |
| Input voltage | `0xEDBB` | un16 | panel voltage, 0.01 V |
| Input power | `0xEDBC` | un32 | panel power, 0.01 W |
| Input current | `0xEDBD` | un16 | 0.1 A |
| Charger internal temperature | `0xEDDB` | sn16 | 0.01 °C |
| User yield | `0xEDDC` | un32 | 0.01 kWh, reset by writing 0 |
| Error code | `0xEDDA` | un8 | charger error code |

> **Correction:** earlier versions of this document listed `0xEDEC` as the MPPT error code, yield in Wh
> and the charger temperature in 0.01 K. According to the document `0xEDEC` is the **battery
> temperature** (0.01 K), the error code is `0xEDDA`, yields are in 0.01 kWh and the internal
> temperature in 0.01 °C.

### BMS registers

The documented BMS registers (`0x0370`–`0x0372`, see above) are listed for the Lynx Ion only. The
Lynx Smart BMS answers the following registers from the register list (`reg-info.pdf`); their byte
layouts are not public:

| Register | Hex    | Type | Description |
|----------|--------|------|-------------|
| BMS flags | `0x2100` | un32 | bit field; bit 25 = allowed to charge, bit 26 = allowed to discharge |
| BMS error | `0x2101` | un8 | error code |
| BMS state | `0x2102` | un8 | state |
| BMS warnings/alarms | `0x2107` | un32 | bit field |
| Allow-charge off reason | `0xEC47` | un16 | why charging is blocked |
| Allow-discharge off reason | `0xEC46` | un16 | why discharging is blocked |
| Relay control | `0x034E` | un8 | 0 = open, 1 = closed (only in relay mode 2) — **not supported by the Lynx Smart BMS** (NACK `0x8001`, 2026-12-16) |
| Relay mode | `0x034F` | un8 | 0 alarm, 1 charger, 2 remote, 3 always open, … — **not supported by the Lynx Smart BMS** (NACK `0x8001`, 2026-12-16) |

The `0x2100` bit positions come from a Victron developer's comment in
[victronenergy/venus#357](https://github.com/victronenergy/venus/issues/357) (2018). They match a
Lynx Smart BMS (both bits set while charging and discharging are allowed). The raw value is logged
at DEBUG level (`BMS flags: 0x…`).

### DVCC limits

`0x0390`–`0x0393` are not in the public document (`0x2015` is: "Dynamic Charger Control", charge
current limit in 0.1 A, expires after 60 s). A Lynx Smart BMS broadcasts them about every 5 s (capture
2026-12-14, 2 min of VE.Can traffic). The meaning follows from a VE.Bus capture of the same system:
the GX passes CVL, discharge voltage and DCL on to the Multiplus unchanged
(`3D 0F <CVL> <CCL> 00 <DVL> <DCL> 00`), the CCL it sends is its own smaller DVCC limit.

| Register | Hex    | Type | Scale | Example | Description |
|----------|--------|------|-------|---------|-------------|
| Charge voltage limit (CVL) | `0x0390` | un16 | 0.01 V | 1420 = 14.20 V | sensor `type: charge_voltage_limit` |
| Charge current limit (CCL) | `0x0391` | un16 | 0.1 A | 2000 = 200.0 A | sensor `type: charge_current_limit` |
| Discharge voltage limit (DVL) | `0x0392` | un16 | 0.01 V | 1040 = 10.40 V | sensor `type: discharge_voltage_limit` |
| Discharge current limit (DCL) | `0x0393` | un16 | 0.1 A | 6000 = 600.0 A | sensor `type: discharge_current_limit` |
| (same values) | `0x2001` / `0x2015` / `0x2017` | un16 | | 1420 / 2000 / 6000 | DVCC registers, also sent by the GX (`0x2001`) |

The data bytes are 4 long (`8C 05 00 00`); the value is the low 16 bits.

### Comparison with the GX (remote console, 2026-12-15)

The values the component reads were compared with what a GX shows for the same Lynx Smart BMS 500
(firmware v1.18) in its remote console, at the same time:

| GX (remote console) | GX value | Component | Component value |
|---|---|---|---|
| Firmware / serial number | v1.18 / HQxxxxxxxxx | `0x0102` / `0x010A` | v1.18 / HQxxxxxxxxx ✅ |
| State of charge | 65 % | `0x0FFF` | 64.77 % ✅ |
| CVL / CCL / DCL | 14.20 V / 200 A / 600 A | `0x0390` / `0x0391` / `0x0393` | 14.20 V / 200.0 A / 600.0 A ✅ |
| History: deepest discharge, cycles, full discharges | −165.0 Ah, 2, 0 | `0x0300`, `0x0303`, `0x0304` | −165.0 Ah, 2, 0 ✅ |
| History: total Ah drawn | 525.5 Ah | `0x0305` | 525.5 Ah ✅ |
| History: min / max voltage | 6.19 V / 15.80 V | `0x0306` / `0x0307` | 6.19 V / 15.80 V ✅ |
| History: synchronisations | 2 | `0x0309` | 2 ✅ |
| History: discharged / charged energy | 8430 Wh / 9150 Wh | `0x0310` / `0x0311` | 8.43 / 9.15 kWh ✅ |
| Allow to charge / discharge | yes / yes | `0x2100` bit 25 / 26 | on / on ✅ (raw `0x06000080`) |
| Battery capacity | 200 Ah | `0x1000` | 200 Ah ✅ |

The GX does not show last/average discharge (`0x0301`/`0x0302`).

Shown by the GX but **not decoded yet** (register unknown, candidates for a capture of the GX
traffic):

| GX | Value | Note |
|---|---|---|
| State | "Running" | probably `0x2102` (BMS state) |
| Error | "#0 No error" | `0x2101` (BMS error), decoded by `text_sensor` `type: bms_error`; see below |
| Error history | last four errors with timestamps: #25, #25, #26, #26 | solved: `0x2110` (codes) and `0x2115`–`0x2118` (uptime at the error), see the register scan below |
| Consumed amp hours | −73.8 Ah | maybe `0xEEFF` (VE.Direct "consumed Ah") |
| System switch | enabled | maybe `0x2100` bit 7 (set in `0x06000080`) |
| Alarms | high/low cell voltage, high current, low SoC, temperature low/high, internal temperature high, battery communication lost, faulty contactor, cell measurement error | probably `0x2107` (warnings/alarms bit field) |
| Fuses "Distributor A" | four fuses with user names ("Kleinverteiler", "Orion XS", "AUX", "230V Wandler"), state OK | names: `0x2160`–`0x2163` (fast packet), see the register scan below; alarm "Distributor A Fuse n Blown" |
| Battery bank nominal voltage | 12 V | maybe `0xEDEF` (battery voltage selection) |

**Error numbers:** the GX shows the BMS errors as "#25 Pre-Charge error" and "#26 Safety contactor
error". These numbers match the bit positions of the documented Lynx Ion error flags `0x0372`
(bit 25 = pre-charge error, bit 26 = contactor error). The error code in `0x2101` most likely uses
the same numbering (0 = no error), so the component uses the `0x0372` bit list as the text table
(`lynx_error_text()` in `vecan_codec.h`). Not verified yet with a raw `0x2101` value ≠ 0.

### VE.Can network as the GX sees it (2026-12-15)

Remote console → Settings → Connectivity → VE.Can port → Devices (NMEA2000-out on the GX: off):

| Node | Manufacturer | Address | Unique identity | Firmware |
|---|---|---|---|---|
| Cerbo GX ("custom") | 358 (Victron) | 225 | 500 | v3.86 |
| Lynx Smart BMS HQxxxxxxxxx | 358 | 41 (`0x29`) | 3xxxxx | 1.18 |
| this component (camper-c1), listed as "undefined" | 2046 | 64 (`0x40`) | 1934288 | — |

The address claim works: the GX lists the component as an online node with the claimed address and
the identity derived from the MAC (`0x1D83D0` = 1934288), without a conflict. Model name, firmware
and serial number stayed empty because the component did not answer ISO requests for PGN 126996
(product information). Since then it answers them (model "ESPHome victron_vecan", software =
ESPHome version, model version = node name, serial = MAC). Checked on the same GX: the node is now
listed as "ESPHome victron_vecan [1934288]" with firmware 2026.11.3 and serial number 28372F9D8390.

The GX device page of the Lynx confirms the product id `0xA3E5` read from `0x0100`.

DVCC settings of this GX (System setup → Charge control): DVCC forced on, charge current limit
15 A, SVS (shared voltage sense) forced on, STS forced off, SCS on but "disabled (external
control)", controlling BMS: Lynx Smart BMS (automatic). This explains two values of the capture
below: the GX passes its own 15 A instead of the BMS's 200 A on to the Multiplus, and with SVS on the
GX sends the battery voltage (`0x2002` = 13.19 V, the Lynx voltage) to the other devices.

### Capture with `dump_frames` (2026-12-15, about 5.5 min, GX and Lynx on the bus)

7156 VE.Can frames, recorded with `dump_frames: true` on camper-c1 while the remote console showed
consumed Ah −74.4 Ah, SoC 64 %, state "Running", error #0, switch "On", all alarms OK, all fuses OK.

**The GX requests only one thing:** `VREQ 0x0300/0xFFE0` (the whole history page with a mask,
79 times, about every 4 s). Everything else it gets from broadcasts of the BMS. So the Lynx Smart BMS
supports masked requests, and a GX relies on them.

Broadcast by the Lynx Smart BMS (address 41) without a request:

| Register | Count | Value(s) | Meaning |
|---|---|---|---|
| `0x0FFF` | 570 | `32 19` … `30 19` | SoC 64.50 … 64.48 % |
| `0x0FFE` | 502 | `D0 29` … | time to go, 10704 min |
| `0x0120` | 477 | increasing | uptime, s (about every 0.7 s) |
| `0xEC43` | 460 | `F9 74` … `FC 74` | **unknown**, 29945 … 29948; as 0.01 K = 26.3 °C (internal temperature?) |
| `0xED8F` / `0xED8D` | 293 / 101 | `FB FF` / `21 05` | channel current −0.5 A / voltage 13.13 V |
| `0x0300`–`0x0311` | 34 … 223 | | history (also answers to the GX's masked request) |
| `0x0308` | 104 | `FF FF FF 7F` | seconds since full charge: **not available** |
| `0x0200` | 95 | `03` | **device mode 3 = On** (the GX shows "Switch: On") |
| `0x0201` | 95 | `03` | device state 3 (Bulk) |
| `0x0390`–`0x0393`, `0x2015` | 95 each | 14.20 V / 200 A / 10.40 V / 600 A / 200 A | DVCC limits |
| `0x2001` / `0x2017` | 10 / 7 | 14.20 V / 600 A | DVCC limits |
| `0x2100` | 94 | `80 00 00 06` | BMS flags: bits 7, 25, 26 |
| `0x2101` | 94 | `00` | error #0 (no error) |
| `0x2102` | 94 | `09` | **BMS state 9 = Running**, same numbering as `0x0371` of the Lynx Ion (the GX shows "Running") |
| `0x2107` | 94 | `55 15 55 05` | **alarms**, presumably 2-bit fields: thirteen `01` and one `00` while all alarms are OK |
| `0x2108` | 4 | `95 15 00 00` | **unknown**, rare (every ~80 s); candidate for the distributor fuses |
| `0x210C` | 96 | `FF 7F` | not available (sn16) |
| `0xEEFF` | 96 | `18 FD FF FF` | **consumed Ah**, sn32 0.1 Ah = −74.4 Ah (the GX shows −74.4 Ah) |
| `0x010B` | 1 | fast packet | model name |

Broadcast by the GX (address 225): `0x0FFF` (SoC, repeated from the BMS), `0x2001` (CVL 14.20 V),
`0x2002` (13.13 V = battery voltage, SVS), `0x200E` (`0D` = 13, constant, meaning unknown), `0x201C`
(`00`). The GX also sent 5 ISO requests to camper-c1 (product information).

On VE.Bus at the same time (49826 frames) the GX sent, apart from its regular `21 00` and `00 E4`…`E7`
frames: `3D 0F 8C 05 96 00 00 10 04 70 17 00` (CVL 14.20 V, CCL 15.0 A, DVL 10.40 V, DCL 600 A),
`3D 10 21 05 00` (battery voltage 13.13 V), `38 04 81` (SoC 129 × 0.5 % = 64.5 %) and `38 05 00`.

Raw frames: `captures/2026-12-15-gx/` (outside the repository).

### VictronConnect over VRM (capture 2026-12-16)

VictronConnect 6.52 (Windows) opened the Lynx Smart BMS through VRM remote access (installation →
Devices → Lynx), while camper-c1 recorded with `dump_frames` (about 10 min, about 9 000 VE.Can
frames). Each page was open for about 20 s, with a marker in a separate file before each change.

**Result: VictronConnect does not read the Lynx over VE.Can for its pages.** Status, distributor,
history (including the error history with time stamps), trends, settings and the "Distributor A"
fuse page showed values with no new frame on the bus: the GX kept sending only its regular
`VREQ 0x0300/0xFFE0`. These values come from data the GX already holds. Only the **product
information** page made the GX send single requests to the Lynx:

| Request (GX → Lynx) | Answer | Note |
|---|---|---|
| `0x0110` | `FF 00 01 FE` | UDF (update) version, as before |
| `0x0101` | `00 00 00 00` | not in the public document |
| `0xEC7E` | NACK `0x8001` | unknown |
| `0x0105` | `00 00 00 00` | as before |
| `0xEC65` | fast packet, 16 bytes (device specific, not shown) | unknown, looks like a key |
| `0xEC66` | fast packet, 6 bytes (device specific, not shown) | unknown |

The page showed: product "Lynx Smart BMS 500" (`A3E5`), serial number "0xxxxxx HQxxxxxxxxx" (unique
identity 3xxxxx + `0x010A`), VE.Can device instance 0, custom name "Lynx Smart BMS HQxxxxxxxxx"
(`0x010C`), firmware v1.18 ("latest version"), bootloader v1.00 (register not identified).

What VictronConnect shows on the other pages (for the decoding of known registers and as the list
of settings this BMS has):

| Page | Value shown | Register |
|---|---|---|
| Status | Mode: On (button "Switch off") | `0x0200` = 3 (On), confirmed |
| Status | State: "In Betrieb" (running) | `0x2102` = 9 |
| Status | Charge / discharge allowed: yes / yes | `0x2100` bits 25 / 26 |
| Status | 13.12 V, −0.5 A, −7 W, consumed −84.6 Ah, time to go 6d 19h, SoC 60 % | `0xED8D`, `0xED8F`, —, `0xEEFF`, `0x0FFE`, `0x0FFF` |
| Distributor | Distributor A connected, B/C/D not available | unknown (probably in `0x2108`) |
| Distributor | Distributor A fuses "Kleinverteiler", "Orion XS", "AUX", "230V Wandler": OK | names unknown on VE.Can (see `0x2162`) |
| History | deepest discharge −165 Ah, total drawn 536 Ah, discharged / charged energy 8.6 / 9.1 kWh, synchronisations 2, lowest / highest voltage 6.19 / 15.80 V, min / max cell temperature "--" | `0x0300`, `0x0305`, `0x0310`/`0x0311`, `0x0309`, `0x0306`/`0x0307`, `0x0386` (n/a) |
| History | last errors: pre-charge error 2026-04-01 22:49, pre-charge error 2026-04-01 22:47, contactor error, contactor error (no time stamp) | not on the bus |
| Settings: system | battery bank voltage 12 V, capacity 200 Ah, parallel batteries 1 | `0xEDEF`, `0x1000`, unknown |
| Settings: BMS | current direction "Normal", pre-alarm disabled | unknown |
| Settings: relay | relay mode "Alarm relay", alarm relay mode "Intermittent" | not `0x034F` (NACK, see "Relay registers"); alarm relay mode = `0x2103` bit 1 |
| Settings: DVCC | discharge current limit on pre-alarm: no; absorption time 2h 0m; repeated absorption every 30 days; SoC threshold 70 % | unknown |
| Settings: battery monitor | charged voltage 13.9 V, tail current 4.0 %, charged detection time 3 min, low SoC warning 15 %, discharge floor 10 %; set SoC manually (59.7 %); "Synchronise SoC to 100 %" | `0x1001` (charged voltage), the others presumably among `0x1002`–`0x1009` (not checked); synchronise = command `0x102C` |
| Settings: Distributor A | fuse monitoring switch per fuse (#1–#4, all on) with the user names | unknown |

The Lynx Smart BMS has **no** settings for voltage, auxiliary-input, temperature or mid-point alarms
or relay thresholds (`0x0320`–`0x0362`): VictronConnect shows none of them, and the relay only has the
modes above.

The capture therefore answers none of the open register questions (error history, fuse names,
`0x2107`/`0x2108` bits, `0x0140`, `0x0144`, `0x2103`, `0x210B`, `0x210D`, `0x2150`, `0x2152`,
`0x0090`, `0x0387`, `0xEC43`). The register scan below, done right after, found the error history
and the fuse names.

Raw frames, page markers (byte offsets) and screenshots: `captures/2026-12-16-victronconnect/`
(outside the repository).

### Register scan with masked requests (capture 2026-12-16)

camper-c1 polled 68 temporary internal sensors (`register:` with `data_type: un32`), four per
16-register block, so the component sent one masked request (`mask 0xFFF0`) per block and the Lynx
answered every register it has in that block. Blocks: `0x0090`, `0x0100`, `0x0140`, `0x0380`,
`0x1000`, `0x2100`–`0x2180`, `0xEC40`, `0xEC60`, `0xEC70`. 4 minutes with `dump_frames`, values
compared with the VictronConnect screenshots of the same day.

**Error history (solved):**

| Register | Value | Meaning |
|---|---|---|
| `0x2110` | `19 19 1A 1A` | **last four BMS errors**, one byte each, newest first: #25, #25, #26, #26 (pre-charge error, pre-charge error, contactor error, contactor error — as in VictronConnect and on the GX) |
| `0x2115`–`0x2118` | `C5 E0 07 00`, `6B E0 07 00`, `FF FF FF FF`, `FF FF FF FF` | **time of each error**, un32, seconds of Lynx uptime (`0x0120`) when the error happened; `0xFFFFFFFF` = no time stamp |

Check: uptime `0x0120` = 22 869 126 s at 2026-12-16 14:56:38 → the Lynx started on 2026-03-26
22:24:32 (CET). 516 293 s later is 2026-04-01 21:49 CET = **22:49 CEST**, 516 203 s later is
**22:47 CEST** — exactly the times VictronConnect shows; it shows no date for errors 3 and 4. A time
stamp is only meaningful as long as the Lynx has not restarted since. `0x2111`–`0x2114` and
`0x2119`–`0x211F` gave no answer.

**Fuse names (solved):** string registers, fast packet, ASCII without terminator:

| Register | Value | |
|---|---|---|
| `0x2160` | "Kleinverteiler" | Distributor A, fuse 1 |
| `0x2161` | "Orion XS" | Distributor A, fuse 2 |
| `0x2162` | "AUX" | Distributor A, fuse 3 |
| `0x2163` | "230V Wandler" | Distributor A, fuse 4 |
| `0x2170`–`0x2173` | "Fuse_A5" … "Fuse_A8" | default names |
| `0x2130`–`0x2133`, `0x2140`–`0x2143` | "Fuse_E1" … "Fuse_E4", "Fuse_E5" … "Fuse_E8" | default names |

The rest of these blocks also holds default names ("Fuse_B…" to "Fuse_H…"), but the answers to a
masked request come as many fast packets at once and the log lost or mixed frames, so their exact
positions are not certain. The pattern of the clean answers fits four names per distributor:
`0x2160 + 4 × distributor + (fuse − 1)` for fuses 1–4 of distributors A–D, `0x2170 + …` for fuses
5–8 (not checked for B–D). Read the names with single requests, not with a mask.

**Other answers:**

| Register | Value | Meaning |
|---|---|---|
| `0x010C` | "Lynx Smart BMS HQxxxxxxxxx" | custom name (VictronConnect: "Benutzerdefinierter Name"), confirmed |
| `0x010D` | "500A" | installation description 2 |
| `0x010F` | "Nov  9 2026 13:55:07" | a build date/time text, presumably of the firmware |
| `0x010E`, `0x0103`, `0x0105`, `0x0101` | 0 | |
| `0x0104` | 30 | group id |
| `0x0140` | `04 01 00 10` | unknown; `0x0141` → NACK `0x8001` |
| `0x0144` | 13 | unknown |
| `0x0090` | 1 | unknown |
| `0x0387` | 1 | unknown (no answer for `0x0388`–`0x038A`) |
| `0x1000` | 200 | capacity 200 Ah ✅ |
| `0x1001` | 139 | charged voltage 13.9 V ✅ (VictronConnect "Spannung geladen") |
| `0x1002` | 40 | tail current 4.0 % ✅ ("Schweifstrom") |
| `0x1003` | 3 | charged detection time 3 min ✅ ("Zeiterkennung Vollladung") |
| `0x1004` / `0x1005` | no answer | the Lynx has no charge efficiency / Peukert setting |
| `0x1006` | 5 | current threshold 0.05 A (not shown in VictronConnect) |
| `0x1007` | 1 | average time-to-go 1 min (not shown) |
| `0x1008` / `0x1009` | 100 / 150 | low SoC set / clear 10.0 % / 15.0 %; VictronConnect shows "discharge floor 10 %" and "low SoC warning 15 %", so on the Lynx the pair is probably used as these two settings rather than set/clear of one alarm (not verified) |
| `0x2103`, `0x2104` | 0 | unknown |
| `0x2108` | `95 15 00 00` | unknown (answers every request, not only every ~80 s) |
| `0x210B` | 700 | unknown |
| `0x210D` | 1 | unknown |
| `0x2150` | 1 | unknown; possibly "Distributor A connected" (B–D are not available) |
| `0x2151`, `0x2153`–`0x2159` | 0 | unknown |
| `0x2152` | `AA` = 170 = `10101010b` | unknown (bit pattern, maybe four 2-bit fuse states) |
| `0xEC41` | 0 | unknown; `0xEC40`, `0xEC42`, `0xEC60`–`0xEC63`, `0xEC70`–`0xEC73` gave no answer |

`0x2111`–`0x2114`, `0x2119`–`0x212F`, `0x2180`–`0x2183`, `0x0091`–`0x0093` gave no answer. The
component's own requests are not in the frame dump (only received frames are logged).

Raw frames: `captures/2026-12-16-register-scan/` (outside the repository).

### Second register scan: looking for the settings (capture 2026-12-16)

Same method, 96 internal sensors, to find the Lynx settings VictronConnect shows but no known
register carries (absorption time 2h 0m, repeated absorption every 30 days, SoC threshold 70 %,
discharge current limit on pre-alarm, current direction, pre-alarm, alarm relay mode, parallel
batteries). Scanned blocks: `0x0310`, `0x0320`, `0x0330`, `0x0340`, `0x0350`, `0x0360`, `0x0370`,
`0x1010`, `0x2000`–`0x2030`, `0x2190`–`0x2210`, `0xEC50`, `0xEDE0`, `0xEDF0` (the command blocks
`0x1020`/`0x1030` were left out on purpose). Recorded from the reboot of camper-c1 on, because the
component drops unsupported registers within the first cycles.

**Result: none of these blocks holds a register apart from those already known** (`0x0310`/`0x0311`,
the DVCC broadcasts `0x2001`, `0x2015`, `0x2017`). The Lynx answered:

- `VREQ 0x2000/0xFFF8` with NACK `0x8001` (although `0x2001` exists: a masked request is apparently
  rejected when its base register does not exist), then `0x2000` alone with NACK `0x8001`;
- `0xEDE0`–`0xEDE3` and `0xEDF0`–`0xEDF3` (VE.Direct charger settings) with NACK `0x8001`, after
  the group requests got no answer twice;
- all other blocks with nothing at all, in 7 minutes and about 40 poll cycles. In particular the
  alarm and relay thresholds `0x0320`–`0x0362` and the Lynx Ion BMS registers `0x0370`–`0x0372` do
  not exist on the Lynx Smart BMS.

Candidates among the registers found earlier (not verified, would need a change of the setting):

| Register | Value | Candidate |
|---|---|---|
| `0x210B` | 700 | SoC threshold 70 % (0.1 %) — **confirmed**, see the next section |
| `0x210D` | 1 | number of parallel batteries (1), or a mode |
| `0x2103` | 0 | discharge current limit on pre-alarm "no", current direction "normal" or pre-alarm "disabled" |
| `0x2104` | 0 | as `0x2103` |
| `0x2150` | 1 | Distributor A connected, or parallel batteries |

Absorption time (2 h) and the repeated absorption interval (30 days) did not show up as any value
in either scan (found later: `0xEDF9`/`0xEDF8`, see the next section) (looked for 2, 120, 200, 7200, 30, 720 and 2 592 000; the only 200 is the capacity
`0x1000`).

Raw frames: `captures/2026-12-16-register-scan-2/` (outside the repository; `-b-from-boot` starts
before the reboot).

### Changing the SoC threshold in VictronConnect (capture 2026-12-16)

The DVCC setting "SoC threshold" (Schwellenwert des Ladezustands) was changed in VictronConnect over
VRM from 70 % to 75 % and back, with `dump_frames` running. The GX wrote it with a plain VREG frame
to the Lynx (PGN 61184, destination 41):

| Frame (GX → Lynx) | Meaning |
|---|---|
| `66 99 0B 21 EE 02 00 00` | `0x210B` = 750 → **75.0 %** |
| `66 99 0B 21 BC 02 00 00` | `0x210B` = 700 → 70.0 % (restored) |

The Lynx broadcast the new value right after each write. **`0x210B` = SoC threshold, un16, 0.1 %**
(confirmed). No other register was written.

This time VictronConnect also **read the settings through the GX** with single requests (the first
capture over VRM, see above, showed none; probably the settings had not been loaded yet or were taken
from a cache). Order of the requests and the answers:

| Request | Answer | Meaning |
|---|---|---|
| `0xEC7F` | NACK | |
| `0x2107`, `0x2101`, `0xEDEC`, `0xED8F`, `0xED8D`, `0x0FFE`, `0x0FFF`, `0x010A`, `0x2102`, `0x2104` | known values | status page; `0xED8C` (NACK) |
| `0x0144` | 13 | unknown |
| `0x0150`, `0x034E`, `0x0380` | NACK | relay control and battery configuration do not exist on the Lynx |
| `0x0207` | 0 | unknown (`0x0205`: no answer seen) |
| `0xEDEF`, `0xEDEA` | 12, 12 | battery bank voltage 12 V |
| `0x1000` | 200 | capacity 200 Ah |
| `0x0387` | 1 | **probably the number of parallel batteries** (asked right after the capacity; VictronConnect shows 1) |
| `0x2103` | 0 | one of current direction / pre-alarm / alarm relay mode / discharge limit on pre-alarm (all at their first option) |
| `0xEDF8` | 3000 | **repeated absorption interval, 0.01 day → 30 days** |
| `0xEDF9` | 200 | **absorption time, 0.01 h → 2 h 0 min** |
| `0x210B` | 700 | **SoC threshold, 0.1 % → 70 %** |
| `0x1001`, `0x1003`, `0x1008`, `0x1009` | 139, 3, 100, 150 | charged voltage 13.9 V, charged detection time 3 min, low SoC 10 % / 15 % |
| `0x2160`–`0x217F`, `0x2130`–`0x214C` | strings | all fuse names, single requests |
| `0x2151`, `0x2152`, `0x2154`, `0x2157`, `0x2158` | 0, 170, 0, 0, 0 | distributor/fuse states (unknown) |
| `0x0300`–`0x0311` | known values | history; `0x0312`, `0x0384` NACK |
| `0x2110`–`0x2117` | known values | error history; `0x2111`–`0x2113` NACK |
| `0x0090` | 1 | unknown; `0x0091` NACK |
| `0x01A0`–`0x01A4`, `0xEC12` | NACK | |
| `0xEC3F` | 1 | unknown; `0xEC7D`: no answer seen |

The fuse-name requests confirm the layout of the first register scan for all distributors:
`0x2167` = "Fuse_B4", `0x2177` = "Fuse_B8", `0x217B` = "Fuse_C8", `0x2134` = "Fuse_F1", `0x2139` =
"Fuse_G2", `0x214C` = "Fuse_H5", i.e. fuses 1–4 of distributor A–D at `0x2160 + 4 × d + (f − 1)`,
fuses 5–8 at `0x2170 + …`, distributors E–H at `0x2130`/`0x2140`.

`0xEDF8`/`0xEDF9` did not show up in the second register scan although they exist: the Lynx did not
answer the masked request on `0xEDF0`, whose base register does not exist (see above). A block scan
therefore only works when the base register of the block exists.

Raw frames: `captures/2026-12-16-soc-threshold-write/` (outside the repository).

### Settings bit field 0x2103 and fuse "in use" (capture 2026-12-16)

Each remaining Lynx setting was changed once in VictronConnect over VRM and set back right away,
with `dump_frames` running. The GX wrote:

| Setting (VictronConnect) | Change | GX → Lynx | Back |
|---|---|---|---|
| Pre-alarm (Voralarm) | disabled → enabled | `0x2103` = `01 00 00 00` | `00 00 00 00` |
| Discharge current limit on pre-alarm | no → yes | `0x2103` = `08 00 00 00` | `00 00 00 00` |
| Alarm relay mode | intermittent → continuous | `0x2103` = `02 00 00 00` | `00 00 00 00` |
| Current direction | normal → reversed | `0x2103` = `80 00 00 00` | `00 00 00 00` |
| Fuse #4 "in use" (Distributor A) | on → off | `0x2163` = empty string | name written again |

**`0x2103` = settings bit field (un32):** bit 0 pre-alarm, bit 1 alarm relay continuous
(0 = intermittent), bit 3 discharge current limit on pre-alarm, bit 7 current direction reversed.
The GX writes all four bytes; the Lynx broadcasts the new value right after. Bits 2, 4–6 are unknown
(the relay mode — alarm relay / alternator ATC / indicator lamp — was not changed, because it switches
the relay; it may be in these bits, `0x034F` is not answered by the Lynx).

**Fuse "in use"** is not a register of its own: switching it off makes the GX write an empty name to
`0x2160 + …`, and switching it on asks for a name again. The write of the name itself (a string, so a
fast packet from the GX) did not show up in the frame dump; after a restart of camper-c1 the
component read "230V Wandler" again from `0x2163`, so the name was restored.

Not changed on purpose: battery bank voltage and number of parallel batteries (they change the
measurement; `0x0387` = 1 stays the candidate for the latter) and the relay mode.

**Write from the component:** the switch `pre_alarm` on camper-c1 (address 64) wrote `0x2103`
read-modify-write; the Lynx accepted it and broadcast bit 0 set, then cleared again after the second
write. The other bits stayed 0. So the Lynx accepts setting writes from a node other than the GX.

Raw frames and markers: `captures/2026-12-16-settings-writes/` (outside the repository).

### Relay registers 0x034E / 0x034F (capture 2026-12-16)

The documented relay registers were requested by the component itself (two read-only sensors on
camper-c1, poll interval raised to 60 s so the answers come after the log stream is up). The Lynx
answered both with NACK `0x8001` (not supported) to address 64:

```
29>40 61184 1CEF4029 66 99 02 00 4E 03 01 80 | VACK 0x034E 0x8001
29>40 61184 1CEF4029 66 99 02 00 4F 03 01 80 | VACK 0x034F 0x8001
```

So the Lynx Smart BMS does not have them; earlier "reading ✅" notes for the relay were wrong (the
"BMS Relay" entity on camper-c1 is an old optimistic template switch, not the component's relay
switch). The relay mode the Lynx shows in VictronConnect (alarm relay / alternator ATC / indicator
lamp) lives in another register, possibly in the unknown bits of `0x2103`.

Raw frames: `captures/2026-12-16-relay-registers/` (outside the repository).

### Remaining settings and write tests (capture 2026-12-16)

Changed once in VictronConnect over VRM and set back, with `dump_frames` running:

| Setting (VictronConnect) | Change | GX → Lynx |
|---|---|---|
| Discharge floor (Entladeboden) | 10 → 11 → 10 % | `0x1008` = 110, then 100 |
| Low SoC warning (Niedrige SoC-Warnstufe) | 15 → 16 → 15 % | `0x1009` = 160, then 150 |
| Number of parallel batteries | 1 → 2 → 1 | `0x0387` = `02 00 00 00`, then `01 00 00 00` |
| Fuse #3 name | "AUX" → "AUX2" → "AUX" | single frame `66 99 62 21 41 55 58 32`, then `… 41 55 58 00` |
| Fuse #2 name | "Orion XS" → "Orion XS2" → "Orion XS" | fast packet (PGN 126720, `1DEF29E1`, addressed to the Lynx): `66 99 61 21` + ASCII, no terminator |

So `0x1008` is the discharge floor and `0x1009` the low SoC warning (the documented meanings
"low SoC" / "low SoC clear" do not fit the Lynx), and `0x0387` is the number of parallel battery
strings. A name of up to 4 characters is written as a plain VREG frame, a longer one as a VREG fast
packet; the component can only send single frames so far, so it cannot write longer names.

Written from camper-c1 (address 64) with the component's `number`/`switch` presets, each changed and
restored, every value read back from the Lynx: SoC threshold `0x210B`, absorption time `0xEDF9`,
repeated absorption interval `0xEDF8`, charged voltage `0x1001`, tail current `0x1002`, charged
detection time `0x1003`, discharge floor `0x1008`, parallel batteries `0x0387`, and the `0x2103` bits
0, 1, 3, 7. All were accepted.

Not tested on purpose: device mode `0x0200` "off" (opens the contactor and disconnects the battery),
battery bank voltage (a wrong value trips the BMS), relay mode (switches the relay; register still
unknown), set SoC `0x0FFF`, synchronise `0x102C` and clear history `0x1030` (they change SoC or
history).

Raw frames and markers: `captures/2026-12-16-settings-writes-2/` (outside the repository).

### Relay mode 0x2104 (capture 2026-12-16)

Relay mode changed in VictronConnect from "Alarm relay" to "Indicator lamp" and back:

| Change | GX → Lynx |
|---|---|
| Alarm relay → Indicator lamp | `0x2104` = `02 00 00 00` |
| Indicator lamp → Alarm relay | `0x2104` = `00 00 00 00` |

**`0x2104` = relay mode** (un32 as written by the GX): 0 alarm relay, 2 indicator lamp; 1 is
presumably "Alternator ATC" (third option in VictronConnect, not set: in that mode the relay closes
while the contactor is closed). The alarm relay mode row disappears in VictronConnect when the relay
mode is not "Alarm relay". The component's select preset is `lynx_relay_mode`.

Raw frames and markers: `captures/2026-12-16-relay-mode/` (outside the repository).

### Low SoC alarm and status bit fields (capture 2026-12-17)

The low SoC warning (`0x1009`) was raised from 15 % to 55 % from camper-c1 while the SoC was 49.8 %,
then set back to 15 % after about 45 s (`dump_frames` running). Within one broadcast cycle:

| Register | Normal | Low SoC warning active |
|---|---|---|
| `0x2100` BMS flags | `80 00 00 06` | `80 00 20 06` — **bit 21 set** |
| `0x2107` alarms | `55 15 55 05` | `55 29 55 05` |
| `0x2108` | `95 15 00 00` | `55 15 00 00` |

All three went back to the normal values right after the warning was set back to 15 %.

**`0x2107`:** read as sixteen 2-bit fields (field n = bits 2n, 2n+1), `01` = OK. The low SoC warning
switched **fields 5 and 6** (bits 10–11 and 12–13) from `01` to `10` at the same time; the other
fields stayed `01`, fields 7 and 15 stay `00` (not used). Presumably one field is the low SoC alarm
itself and the other a summary (e.g. "any alarm"/the alarm relay); which is which needs a second,
different alarm. So far: `10` = active.

**`0x2108`:** field 3 (bits 6–7) went from `10` to `01`. Its fields are not the same kind as in
`0x2107` (here `10` is the normal state); possibly the alarm relay / outputs. Unknown.

**`0x2100` bit 21:** set while the low SoC warning is active (bits 7, 25, 26 as before).

Not decoded yet: the other alarms of `0x2107` (they need the condition to occur, e.g. temperature or
cell voltage, and cannot be raised safely).

Also found by comparing earlier captures and documents:

| Register | Value | Meaning |
|---|---|---|
| `0x2152` | `AA` (all fuses in use) → `6A` while fuse #4 was "not in use" → `AA` again | **fuse states of distributor A**, 2 bits per fuse (fuse n = bits 2(n−1)…): `10` = in use/OK, `01` = not in use; "blown" presumably `11` (not seen) |
| `0x0090` | 1 | **Bluetooth mode** (BMV-7xx HEX protocol: "Bluetooth mode", 0x0090); presumably 1 = enabled |

Raw frames and markers: `captures/2026-12-17-low-soc-alarm/` (outside the repository).

### Bluetooth mode 0x0090 (test 2026-12-18)

`0x0090` is the Bluetooth mode (BMV-7xx HEX protocol: 0 = off, 1 = on); the Lynx Smart BMS reports 1.
Written from camper-c1 (switch preset `bluetooth`, read-modify-write of bit 0 as un32): off, read back
0, on again, read back 1. The Lynx accepts it over VE.Can. With Bluetooth off VictronConnect cannot
reach the Lynx over Bluetooth any more; VE.Can (GX or this component) can switch it on again.

### Second GX restart (capture 2026-12-16, VE.Bus dump off)

Same procedure with the VE.Bus frame dump switched off and the fast-packet reassembler keyed on the
sequence id. The GX now also asked for `0x0090` and `0xEC80` (the Lynx: NACK `0x8001`) and got
more answers:

| Register | Value | Meaning |
|---|---|---|
| `0xEDEF` | `0C` = 12 | **nominal voltage 12 V** ("Battery voltage selection" in the public document; the GX shows "12 Volt") |
| `0x0104` | `1E` = 30 | group id |
| `0x0110` | `FF 00 01 FE` | UDF (update) version |
| `0x0181` / `0x0182` | `FF 00 01 FE` / `FF 03 01 FE` | unknown |
| `0x010E` | 0 | identify off |
| `0x2117` | `FF FF FF FF` | not available |
| `0x2152` | `AA` = 170 | unknown |
| `0x210B` | `BC 02` = 700 | unknown |
| `0x010D` (fast packet) | "500A" | installation description 2 |
| `0x010C` (fast packet, incomplete) | "Ly… Q23059A…" | installation description 1 = custom name |
| `0x010F` (fast packet, incomplete) | "No… 5:07" | a date/time text, presumably the firmware build date |
| `0x2162` (fast packet, incomplete) | "AU…" (7 bytes) | **presumably the name of fuse 2 ("AUX")**, so `0x2160`–`0x2163` would be the four fuse names |

The log stream still lost frames during the burst after the restart, so most fast packets stay
incomplete even without the VE.Bus dump. Reading the candidates directly (e.g. `0x2160`–`0x2163`,
`0x010C`, `0x010F`) with a request of the component would not depend on the log.

Raw frames: `captures/2026-12-16-gx-reboot-2/` (outside the repository).

### GX restart (capture 2026-12-16)

The Cerbo GX was restarted from the remote console while camper-c1 recorded with `dump_frames`
(10 659 VE.Can frames in 12 minutes). After about 640 frames without the GX it came back and, after
its address claim and product information (PGN 126996/126998, "custom"/"Victron"), asked the Lynx
once for:

| Request | Answer of the Lynx (single-frame VREGs) |
|---|---|
| `VREQ 0x0100/0xFF00` (whole product page) | `0x0100` = `00 E5 A3 FF` (identifier 0, product id `0xA3E5`), `0x0103` = 0 (minimum version), `0x0105` = 0, `0x0121` = n/a, `0x0140` = `04 01 00 10`, `0x0144` = 13, `0x0160` = `00 FF 18 01` and `0x0161` = `01 FF 18 01` (firmware v1.18 of identifiers 0 and 1), several fast packets with strings (model name, custom name "Lynx Smart BMS HQxxxxxxxxx", a date/time text in `0x010F`) |
| `VREQ 0x0300/0xFFE0` | history, as every 4 s afterwards |
| `0x0100`, `0x0102`, `0x1000` | product id, firmware, capacity |
| `0xEDEA` (battery voltage setting = nominal voltage) | not seen in the log |
| `0x2150`, `0x2152` | `0x2150` = 1; `0x2152` not seen |
| `VREQ 0x2100/0xFFE0` (BMS page) | the known BMS registers plus `0x2103` = 0, `0x210D` = 1, `0x0090` = 1, `0x0387` = 1 |
| `0xDF01` (digital switching) | NACK `0x8001` — the Lynx has no switching channels |

The Lynx itself asked the GX for `0x0201` (device state) and `0x0104` (group id; the GX answered
with NACK `0x8000`). The GX also asked camper-c1 (address 64) for `0xDF01` and for PGN 126996;
the component answers the latter and, since then, VREG requests with NACK `0x8000`.

**Limits of this capture:** during the burst after the restart the log stream lost frames — most
fast packets are incomplete, and answers to `0xEDEA`, `0x2152` and the error history are missing.
Error history and fuse names did not show up as single-frame registers; they are presumably among
the lost fast packets or in registers the GX reads later. The meaning of `0x0140`, `0x0144`,
`0x2103`, `0x210D`, `0x2150`, `0x0090`, `0x0387` is not known. The Lynx sends several fast packets
of the same PGN interleaved with different sequence ids; since then the component's reassembler
keys on PGN, sender **and** sequence id and rebuilds them separately.

Raw frames (VE.Can and VE.Bus): `captures/2026-12-16-gx-reboot/` (outside the repository).

### Opening the Lynx pages in the remote console (capture 2026-12-16)

About 17 minutes of `dump_frames` (19 000 VE.Can frames) while the Lynx pages of the remote console
were opened one after another (main page, alarms, IO, diagnostics, fuses, Distributor A, settings,
battery bank). The GX sent **no request apart from its regular `VREQ 0x0300/0xFFE0`**, and no
register appeared that was not already in the capture of 2026-12-15 (no fast packets either). So the
values these pages show but no broadcast carries — error history with time stamps, the user names
of the fuses, the nominal voltage — are not fetched when a page opens. The GX presumably reads them
once (when it starts or when the Lynx appears) and keeps them. Finding these registers needs a
capture while the GX starts or the Lynx reconnects.

`0xEC43` went from 29945 (evening of 2026-12-15) to 29885 … 29888; as 0.01 K that is 26.3 → 25.7 °C,
which supports the internal temperature reading.

### Traffic on a Lynx Smart BMS system (capture 2026-12-14)

2 minutes of VE.Can traffic (250 kbit/s, 1719 frames) with a Lynx Smart BMS (address 41) and a GX
device (address 225). Registers sent without a request:

| Sender | Registers | Interval |
|---|---|---|
| BMS | `0x0FFF` SoC, `0x0308` seconds since full charge | about 1 s |
| BMS | `0x0390`–`0x0393`, `0x2001`, `0x2015`, `0x2017`, `0xED8D`, `0xED8F` | about 5 s |
| GX | `0x2001` (14.20 V), `0x2002` (13.19 V), `0x200E`, `0x201C` | — |

The meaning of `0x200E` and `0x201C` is not known yet.

> **Correction:** early versions polled `0x2027`/`0x2028`. `0x2027` is
> `VE_REG_LINK_TOTAL_DC_INPUT_POWER` in the register list and `0x2028` is not listed — those sensors
> never received a value.

---

## Polling

```
vreg_poll_interval: 10s (configurable)

one cycle per interval:
  - every configured register is requested once
    (with group_requests: neighbouring registers as one masked request)
  - at least 50 ms between two requests
  - addressed to the BMS once known, broadcast (0xFF) before
```

Registers the device has broadcast by itself within the last half interval are skipped (Victron
devices broadcast many VREGs on change; the Lynx Smart BMS sends SoC and seconds since full charge
about once per second). Using half the interval as the limit keeps purely polled registers in every
cycle.

The component does not wait for answers: Victron devices answer every request (value broadcast or
NACK) and the answers are handled asynchronously. Only registers with a configured sensor are polled;
registers rejected with `0x80xx` are dropped.

## BMS timeout

Every broadcast PGN of the BMS (127508, 127506, 127501) counts as a sign of life. Without frames for
`bms_timeout` (default 30 s, `0s` = off) the component sets all values to unknown, forgets the BMS
address and logs a warning. As soon as frames arrive again everything continues normally.

A single VREG that is not received for `vreg_timeout` (default three poll intervals, at least 60 s;
`0s` = off) becomes unknown as well, although the BMS is online.

---

## Reverse engineering

To find further registers of a device:

### 1. candump on Venus OS / a GX device

```bash
ssh root@venus.local
candump -ta -x can0 | grep "1CEF"
```

The GX device polls the BMS continuously via VREGs; the recorded IDs and payloads show the registers
actually in use.

### 2. ESPHome raw logger

Simplest: `dump_frames: true` in the hub logs every received frame with sender, receiver, PGN and,
for VREGs, the decoded request/answer (own frames are not received and therefore not logged):

```
[I][victron_vecan.frame]: E1>29 61184 1CEF29E1 66 99 01 00 07 21 FF FF | VREQ 0x2107/0xFFFF
[I][victron_vecan.frame]: 29>FF 61184 1CEFFF29 66 99 07 21 00 00 00 00 | VREG 0x2107: 00 00 00 00
```

Or by hand in the YAML:

```yaml
canbus:
  - platform: esp32_can
    id: vecan_bus
    tx_pin: GPIO5
    rx_pin: GPIO4
    can_id: 0x1
    use_extended_id: true
    bit_rate: 250kbps
    on_frame:
      - can_id: 0x1CEF0000
        can_id_mask: 0x1FFF0000
        use_extended_id: true
        then:
          - lambda: |-
              if (x.size() >= 6 && x[0] == 0x66 && x[1] == 0x99) {
                uint16_t vreg = x[2] | ((uint16_t) x[3] << 8);
                ESP_LOGI("vreg_sniffer", "VREG 0x%04X from CAN-ID 0x%08X", vreg, can_id);
              }
```

### 3. Telling frames apart

Requests and responses differ in bytes 2–3 (regId):
- **Request:** regId = `0x0001`, requested register in bytes 4–5
- **NACK:** regId = `0x0002`
- **Response:** regId = the register itself

Checking byte 2 alone is not enough: registers with low byte `0x01` (e.g. `0x0201`) would be mistaken
for requests.

---

## Sources

- [VE.Can registers (public PDF)](https://www.victronenergy.com/upload/documents/VE.Can-registers-public.pdf)
- [Register list reg-info.pdf (Victron community)](https://communityarchive.victronenergy.com/storage/attachments/reg-info.pdf)
- [izak/arduino-victron-canbus](https://github.com/izak/arduino-victron-canbus) — reference implementation
- [Victron data communication whitepaper (PDF)](https://www.victronenergy.com/upload/documents/Technical-Information-Data-communication-with-Victron-Energy-products_EN.pdf)
- [Victron community: CAN bus protocol specs](https://community.victronenergy.com/questions/13095/victron-can-bus-protocol-specs.html)
