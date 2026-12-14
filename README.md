# esphome-vecan

![Build](https://github.com/GitNik1/esphome-vecan/actions/workflows/build.yml/badge.svg)

ESPHome external component for Victron Energy devices on **VE.Can** (NMEA 2000 / J1939),
developed and tested with the **Lynx Smart BMS 500**.

🇩🇪 [Deutsche Version](README.de.md)

> [!IMPORTANT]
> **Not an official Victron Energy product.** This project is not affiliated with, endorsed by or
> supported by Victron Energy B.V. "Victron", "Lynx" and "VE.Can" are trademarks of their owners and
> are used here only to describe compatibility.

> [!WARNING]
> This component can **write to your BMS**: switch its relay (`switch`), change settings and the state
> of charge (`number`). A wrong value can disconnect loads or chargers or confuse the battery monitor.
> Several registers come from community sources rather than Victron's public documentation (marked
> below). Use at your own risk — see the [MIT license](LICENSE) (no warranty). Read-only use
> (sensors only) never sends write commands.

---

## Features

- **Battery data** broadcast by the BMS (NMEA 2000 PGNs): voltage, current, temperature, state of
  charge, time to go, contactor and alarm states, product name
- **Victron registers (VREGs)** polled via PGN 0xEF00: high-resolution SoC, allowed to
  charge/discharge, history (cycles, deepest discharge, energy, …), device state — any register can be
  read through the generic `sensor` platform
- **BMS relay** as a `switch`, **settings** as `number`
- Proper bus citizen: **ISO address claim**, ignores frames from other nodes, skips polling registers the
  BMS broadcasts by itself, invalidates all values when the BMS goes silent
- Fast-packet reassembly (PGN 126996, 127506, long VREGs)
- CI: host tests for all decoding, full and minimal ESPHome builds, weekly build against the latest
  ESPHome release

Requires ESPHome **2026.7** or newer and the `esp32_can` (TWAI) platform.

---

## Tested: Lynx Smart BMS 500

13 Dec 2026, Lynx Smart BMS 500 (not NG) with a 12 V battery (200 Ah), ESP32-S3, ESPHome 2026.11.

| Source | Value | Result |
|---|---|---|
| PGN 127508 | voltage, current | ✅ |
| PGN 127508 | temperature | ❌ BMS sends "not available" |
| PGN 127506 | SoC (1 %) | ✅ |
| PGN 127506 | time to go | ✅ "not available" while charging (normal) |
| PGN 127501 | contactor, alarm, low/high voltage | ✅ plausible |
| PGN 126996 | product name ("Lynx Smart BMS 500") | ✅ via ISO request / VREG `0x010B` |
| VREG `0x0201` | device state ("Bulk" while charging) | ✅ |
| VREG `0x0FFF` / `0x0FFE` | SoC 0.01 % / time to go | ✅ SoC is **broadcast** by the BMS about once per second |
| VREG `0x2100` | BMS flags, bit 25/26 allowed to charge/discharge ¹ | ✅ |
| VREG `0x0300`–`0x0302` | deepest / last / average discharge | ✅ (negative = drawn) |
| VREG `0x0303`, `0x0304`, `0x0309` | charge cycles, full discharges, synchronisations | ✅ |
| VREG `0x0305`–`0x0307` | cumulative Ah drawn, min/max battery voltage | ✅ |
| VREG `0x0308` | seconds since full charge | ✅ **broadcast** by the BMS about once per second |
| VREG `0x0310` / `0x0311` | discharged / charged energy | ✅ |
| VREG `0x030A` / `0x030B` | number of low/high voltage alarms | ❌ not supported |
| VREG `0x0385` | min/max cell voltage | ❌ no answer |
| VREG `0x034E` / `0x034F` | relay | ⚠️ reading ✅, switching not tested yet |
| VREG `0x1000`–`0x1009` | battery settings (`number`) | ⚠️ not tested |

¹ Bit positions from a Victron developer's comment in
[victronenergy/venus#357](https://github.com/victronenergy/venus/issues/357), not in the public PDF.

The (non-NG) Lynx Smart BMS does **not provide individual cell voltages** on VE.Can — Lithium Smart
batteries only report allow-to-charge/discharge and alarm signals to it. Cell voltages are only
available via Bluetooth directly from each battery.

**Tip:** values the BMS broadcasts by itself arrive about once per second. Throttle them in your
config, e.g. `filters: [or: [delta: 0.1, throttle: 60s]]` for SoC and `throttle: 60s` for
seconds since full charge.

---

## Hardware

```
Lynx Smart BMS 500                SN65HVD230 (3.3 V CAN transceiver)
  VE.Can port (RJ45)
  pin 1 — CAN H  ──────────────── CANH
  pin 2 — CAN L  ──────────────── CANL
  pin 3 — GND    ──────────────── GND
                                  VCC ── 3.3 V
                                  TXD ── ESP32 GPIO5
                                  RXD ── ESP32 GPIO4
```

| RJ45 pin | Function |
|---|---|
| 1 | CAN H |
| 2 | CAN L |
| 3 | GND |
| 8 | +12 V (do not use) |

- Any ESP32 with a TWAI controller
- **SN65HVD230** or similar 3.3 V transceiver (no level shifter needed)
- 120 Ω termination if the ESP32 is at the end of the bus
- VE.Can always runs at **250 kbit/s**

---

## Installation

```yaml
external_components:
  - source: github://GitNik1/esphome-vecan
    components: [victron_vecan]

canbus:
  - platform: esp32_can
    id: vecan_bus
    tx_pin: GPIO5
    rx_pin: GPIO4
    can_id: 0x1               # required by esp32_can; the component uses its own IDs
    use_extended_id: true
    bit_rate: 250kbps

victron_vecan:
  canbus_id: vecan_bus

  voltage:
    name: "Battery Voltage"
  current:
    name: "Battery Current"
  temperature:
    name: "Battery Temperature"
  state_of_charge:            # PGN 127506, 1 %
    name: "Battery SoC"
  time_to_go:
    name: "Battery Time to Go"
  contactor:
    name: "BMS Contactor"
  alarm:
    name: "BMS Alarm"
  low_voltage_alarm:
    name: "Low Voltage Alarm"
  high_voltage_alarm:
    name: "High Voltage Alarm"
  allow_charge:               # VREG 0x2100 bit 25
    name: "BMS Allow Charge"
  allow_discharge:            # VREG 0x2100 bit 26
    name: "BMS Allow Discharge"
  product_name:
    name: "BMS Product Name"
```

Full example: [`example.yaml`](example.yaml)

### Hub options

| Option | Default | Description |
|---|---|---|
| `canbus_id` | — | ID of the `canbus` component (required) |
| `vreg_poll_interval` | `10s` | Every configured VREG is requested once per interval (50 ms apart) |
| `bms_timeout` | `30s` | No frames from the BMS for this long → all values unknown (`0s` = off) |
| `address` | `0x40` | Own CAN address, claimed via ISO address claim and moved on conflicts |
| `bms_address` | auto | Fix the BMS address instead of auto-discovery (several batteries/shunts on one bus) |

**Deprecated hub keys:** `state_of_charge_vreg`, `time_to_go_vreg`, `min_cell_voltage`,
`max_cell_voltage`, `cumulative_ah_drawn` and `history_min_voltage` still work but log a warning at
build time. Use the sensor platform instead (`type: state_of_charge`, `time_to_go`, `min_cell_voltage`,
`max_cell_voltage`, `cumulative_ah_drawn`, `min_voltage`).

### More VREGs as sensors

```yaml
sensor:
  - platform: victron_vecan
    type: charge_cycles          # preset: register, type, factor and unit filled in
    name: "Charge Cycles"
  - platform: victron_vecan
    type: state_of_charge        # VREG 0x0FFF, 0.01 %
    name: "Battery SoC (precise)"
    filters:
      - or: [delta: 0.1, throttle: 60s]
  - platform: victron_vecan
    register: 0xEC47             # any VREG
    data_type: un16              # un8 | un16 | sn16 | un32 | sn32
    multiplier: 1.0
    value_offset: 0              # byte offset inside multi-field registers
    name: "Charge off reason"

text_sensor:
  - platform: victron_vecan      # device state (0x0201) as text: "Bulk", "Float", "Fault", ...
    name: "BMS State"
```

| `type` | Register | Value |
|---|---|---|
| `state_of_charge` | `0x0FFF` | SoC, 0.01 % |
| `time_to_go` | `0x0FFE` | time to go, min |
| `min_cell_voltage` / `max_cell_voltage` | `0x0385` (offset 0 / 2) | cell voltage, V (not answered by the Lynx Smart BMS) |
| `deepest_discharge` | `0x0300` | deepest discharge, Ah |
| `last_discharge` | `0x0301` | last discharge, Ah |
| `average_discharge` | `0x0302` | average discharge, Ah |
| `charge_cycles` | `0x0303` | charge cycles |
| `full_discharges` | `0x0304` | full discharges |
| `cumulative_ah_drawn` | `0x0305` | cumulative Ah drawn |
| `min_voltage` / `max_voltage` | `0x0306` / `0x0307` | lowest / highest battery voltage, V |
| `seconds_since_full_charge` | `0x0308` | seconds since last full charge |
| `synchronizations` | `0x0309` | automatic synchronisations |
| `low_voltage_alarms` / `high_voltage_alarms` | `0x030A` / `0x030B` | number of alarms |
| `discharged_energy` / `charged_energy` | `0x0310` / `0x0311` | energy, kWh |
| `capacity` | `0x1000` | battery capacity, Ah |
| `charged_voltage` | `0x1001` | charged voltage, V |
| `device_state` | `0x0201` | device state (code) |
| `bms_error` / `bms_state` | `0x2101` / `0x2102` | raw code (meaning not publicly documented) |
| `charge_voltage_limit` / `discharge_voltage_limit` | `0x0390` / `0x0392` | DVCC voltage limits of the BMS, V ¹ |
| `charge_current_limit` / `discharge_current_limit` | `0x0391` / `0x0393` | DVCC current limits of the BMS, A ¹ |

¹ Not in the public document; broadcast by a Lynx Smart BMS about every 5 s and checked against
what a GX device passes on to a Multiplus (see [docs/VREG.md](docs/VREG.md#dvcc-limits)). Usable as
inputs for DVCC without a GX, e.g. the `dvcc` option of esphome-vebus.

Registers and units are taken from Victron's *VE.Can registers* document. Only registers with a
configured sensor are polled. Registers the device rejects (NACK `0x80xx`) are dropped from polling
with a warning in the log. Values carrying the type's "not available" marker are not published.

### BMS relay as a switch

```yaml
switch:
  - platform: victron_vecan
    name: "BMS Relay"
    force_remote_mode: true      # default
```

- Switches the programmable relay via VREG `0x034E` (0 = open, 1 = closed).
- `0x034E` only works in relay mode "remote control" (`0x034F` = 2). With `force_remote_mode: true`
  the component sets the mode to 2 before closing the relay. **This replaces the relay's previous
  function (e.g. alarm relay).**
- The state shown is the one **reported by the BMS**, not the requested one. If the BMS rejects the
  command or is offline, the switch reverts.
- `restore_mode` defaults to `DISABLED`: the relay is never switched on boot.

### Writing settings (number)

```yaml
number:
  - platform: victron_vecan
    type: capacity               # preset
    name: "Battery Capacity"
  - platform: victron_vecan      # custom register
    register: 0x0350
    data_type: sn16
    multiplier: 0.01
    min_value: 0
    max_value: 70
    step: 0.01
    name: "Low voltage relay set"
```

- The value shown is always the one the BMS reports back (after a write and in every poll cycle).
  A rejected write reverts the value and logs the error code.
- Presets (from "Battery settings" of the VE.Can document): `state_of_charge`, `capacity`,
  `charged_voltage`, `charged_current`, `charged_detection_time`, `charge_efficiency`,
  `peukert_coefficient`, `current_threshold`, `average_time_to_go`, `low_soc`, `low_soc_clear`.
- Preset `min_value`/`max_value` are UI limits (from the document where it gives a range, generous
  otherwise) and can be overridden. Whether the Lynx Smart BMS accepts these writes is untested.
- `entity_category` is `config`.

---

## How it works on the bus

- **Address claim:** before its first frame the component claims its address (PGN 60928) with an
  ISO NAME: manufacturer code 2046 (unassigned), industry group 4 (marine), device class 120 /
  function 130 (display) like Victron's own GX interface, identity derived from the MAC. If another
  node wins a conflict, it moves to the next free address. It answers ISO requests for PGN 60928.
- **BMS frames only:** battery PGNs and VREGs from other nodes (second battery, shunt, MPPT) are
  ignored. With several batteries set `bms_address` and use one `victron_vecan` block with its own
  `address` per battery.
- **Polling:** once per `vreg_poll_interval` every configured VREG is requested (50 ms apart). A
  register the BMS has broadcast within the last half interval is skipped.
- **Product name:** requested via ISO request (PGN 59904) for PGN 126996 every 30 s and via VREG
  `0x010B` (model name, fast packet) until one of them answers.
- **BMS timeout:** without frames for `bms_timeout`, all values become unknown, the BMS address is
  forgotten and everything is requested again once it comes back.

Protocol details, frame layouts and all registers: **[docs/VREG.md](docs/VREG.md)**.

### PGN layouts used

| PGN | Bytes (canboat field order) |
|---|---|
| 127508 Battery Status | 0 instance · 1–2 voltage 0.01 V · 3–4 current 0.1 A signed · 5–6 temperature 0.01 K · 7 SID |
| 127506 DC Detailed Status (fast packet, 11 bytes) | 0 SID · 1 instance · 2 DC type · 3 SoC 1 % · 4 SoH 1 % · 5–6 time remaining 1 min · 7–8 ripple 0.001 V · 9–10 remaining capacity Ah |
| 127501 Switch Bank Status | 0 instance · 1 two bits per switch: contactor, alarm, low voltage, high voltage |
| 126996 Product Information (fast packet, 134 bytes) | 4–35 model ID · 36–67 software version · 100–131 serial number |

---

## Tests

```bash
g++ -std=c++17 -Wall -Wextra -Werror -I components/victron_vecan tests/test_codec.cpp -o test_codec && ./test_codec
```

Covers all decoding without ESPHome: CAN IDs, VREG types and frames, ISO request/NAME, PGN
127508/127506/127501, NMEA strings, fast-packet reassembly (incl. lost frames) and the receive tracker.
The CI additionally builds [`test/test-esp32.yaml`](test/test-esp32.yaml) (every option and platform)
and [`test/test-esp32-minimal.yaml`](test/test-esp32-minimal.yaml) (hub only).

---

## Roadmap

- [x] BMS relay as switch, generic VREG sensors, device state as text, settings as number
- [x] Fast-packet VREGs, product name via ISO request and VREG `0x010B`
- [x] ISO address claim, fixed BMS address for several batteries
- [x] CI: host tests, full and minimal build, weekly, early warning against ESPHome dev
- [ ] Meaning of BMS error/state/warning codes (`0x2101`/`0x2102`/`0x2107`) — not publicly documented
- [ ] More devices (Lynx Shunt VE.Can, SmartSolar MPPT CAN) — needs hardware for testing

Reports from other Victron devices are welcome — please open an issue with the device, firmware and
which values work.

---

## References

- [Victron VE.Can registers (public PDF)](https://www.victronenergy.com/upload/documents/VE.Can-registers-public.pdf)
- [Lynx Smart BMS manual](https://www.victronenergy.com/upload/documents/Lynx_Smart_BMS/109358-Lynx_Smart_BMS-pdf-en.pdf)
- [canboat PGN reference](https://canboat.github.io/canboat/canboat.html)
- [ESPHome CAN bus component](https://esphome.io/components/canbus/)
- [izak/arduino-victron-canbus](https://github.com/izak/arduino-victron-canbus) — reference implementation
- [Victron data communication whitepaper (PDF)](https://www.victronenergy.com/upload/documents/Technical-Information-Data-communication-with-Victron-Energy-products_EN.pdf)

## License

[MIT](LICENSE) — provided "as is", without warranty of any kind.
