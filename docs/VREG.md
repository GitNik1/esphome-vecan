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

### NACK (register not supported)

`0x66 0x99 0x02 0x00 regL regH 0x00 0x80` — regId `0x0002`, bytes 4–5 = requested register,
bytes 6–7 = error code (high byte `0x80` = not supported, `0x83` = not allowed). The component
drops a register rejected with `0x80xx` from polling and logs a warning.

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
| Model name | `0x010B` | string32 | — | model name (fast packet) |
| Device state | `0x0201` | un8 | — | device state (0 off, 2 fault, 3 bulk, 4 absorption, 5 float, …) |
| Time to go | `0x0FFE` | un16 | min | remaining runtime |
| State of charge | `0x0FFF` | un16 | 0.01 % | 0–10000 = 0–100 % |
| Battery capacity | `0x1000` | un16 | Ah | nominal capacity |
| Charged voltage | `0x1001` | un16 | 0.1 V | charged voltage |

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
| Discharged / charged energy | `0x0310` / `0x0311` | un32 | 0.01 kWh | |
| Cell voltage | `0x0381` | un8+un8+un16 | 0.01 V | single cell (battery, cell, voltage) — Lynx Ion only according to the document |
| Cell voltage min/max (non-volatile) | `0x0384` | un16+un16 | 0.01 V | history min/max, `0xFFFF` = n/a |
| Battery min/max cell voltage | `0x0385` | un32 | 0.01 V | live min/max (`VE_REG_BATTERY_MIN_MAX_CELL_VOLTAGE`) |
| Battery min/max cell temperature | `0x0386` | un32 | — | live min/max cell temperature |

`0x0385` only appears in the register list (`reg-info.pdf`) without a byte layout; the component
assumes the layout of `0x0384` (bytes 4–5 = min, 6–7 = max). The Lynx Smart BMS did not answer
`0x0385` in tests (while `0x0305`/`0x0306`/`0x2100` answered immediately) — it does not seem to
provide cell voltages on VE.Can.

> **Correction:** early versions of this component read `0x0305`/`0x0306` as min/max cell voltage.
> According to the official document these are the history values above (seen on the device:
> "49.5 V" = 495 Ah drawn, "6.19 V" = lowest voltage).

### MPPT registers (from `izak/arduino-victron-canbus`)

| Register | Hex    | Description |
|----------|--------|-------------|
| Yield today | `0xEDD3` | Wh |
| Max power today | `0xEDD2` | W |
| Yield yesterday | `0xEDD1` | Wh |
| Max power yesterday | `0xEDD0` | W |
| Input voltage | `0xEDBB` | panel voltage, 0.01 V |
| Input power | `0xEDBC` | panel power, W |
| Charger temperature | `0xEDDB` | 0.01 K |
| Total yield | `0xEDDC` | 0.01 kWh |
| Error code | `0xEDEC` | error code |

### BMS registers

BMS registers from the register list (`reg-info.pdf`); their byte layouts are not public:

| Register | Hex    | Type | Description |
|----------|--------|------|-------------|
| BMS flags | `0x2100` | un32 | bit field; bit 25 = allowed to charge, bit 26 = allowed to discharge |
| BMS error | `0x2101` | un8 | error code |
| BMS state | `0x2102` | un8 | state |
| BMS warnings/alarms | `0x2107` | un32 | bit field |
| Allow-charge off reason | `0xEC47` | un16 | why charging is blocked |
| Allow-discharge off reason | `0xEC46` | un16 | why discharging is blocked |
| Relay control | `0x034E` | un8 | 0 = open, 1 = closed (only in relay mode 2) |
| Relay mode | `0x034F` | un8 | 0 alarm, 1 charger, 2 remote, 3 always open, … |

The `0x2100` bit positions come from a Victron developer's comment in
[victronenergy/venus#357](https://github.com/victronenergy/venus/issues/357) (2018). They match a
Lynx Smart BMS (both bits set while charging and discharging are allowed). The raw value is logged
at DEBUG level (`BMS flags: 0x…`).

### DVCC limits

Not in the public register list. A Lynx Smart BMS broadcasts them about every 5 s (capture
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

> **Correction:** early versions polled `0x2027`/`0x2028`. `0x2027` is
> `VE_REG_LINK_TOTAL_DC_INPUT_POWER` in the register list and `0x2028` is not listed — those sensors
> never received a value.

---

## Polling

```
vreg_poll_interval: 10s (configurable)

one cycle per interval:
  - every configured register is requested once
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
