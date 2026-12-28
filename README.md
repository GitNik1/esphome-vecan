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
- **BMS relay** and on/off settings as `switch`, **settings** (battery monitor, alarms, relay) as
  `number`, relay mode as `select`, **commands** (synchronize, clear history, …) as `button`
- Documented **BMS bit fields** as `binary_sensor`, firmware version, serial number and product id as
  `text_sensor`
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
| VREG `0x0385` | min/max cell voltage | ❌ NACK `0x8001` (not supported) |
| VREG `0x034E` / `0x034F` | relay control / relay mode | ❌ not supported: both NACK `0x8001` to single requests of the component (2026-12-16); the Lynx keeps its relay settings elsewhere (relay mode = `0x2104`, alarm relay mode = `0x2103` bit 1) |
| VREG `0x1000` | battery capacity (`number`) | ✅ write accepted (200 Ah rewritten with the same value, 2026-12-15) |
| VREG `0x1001`–`0x1003` | charged voltage, tail current, charged detection time (`number`) | ✅ written and restored from camper-c1 (13.9→13.8→13.9 V, 4.0→4.1→4.0 %, 3→4→3 min, 2026-12-16) |
| VREG `0x1008` / `0x1009` | Lynx: discharge floor / low SoC warning (`number` `low_soc` / `low_soc_clear`) | ✅ mapping confirmed with VictronConnect, written from camper-c1 (10→11→10 %) |
| VREG `0x1004`–`0x1007` | other battery monitor settings (`number`) | ⚠️ not tested; `0x1004`/`0x1005` not answered by the Lynx |
| VREG `0x2103` bit 0 | pre-alarm (`switch`) | ✅ write accepted: on and off again from camper-c1, other bits unchanged (2026-12-16) |
| VREG `0x2103` bits 1, 3, 7 | Lynx settings (`switch`) | ✅ each switched on and off again from camper-c1 (2026-12-16) |
| VREG `0x210B`, `0xEDF9`, `0xEDF8`, `0x0387` | SoC threshold, absorption time, repeated absorption, parallel batteries (`number`) | ✅ written and restored from camper-c1 (70→71→70 %, 2→2.25→2 h, 30→31→30 d, 1→2→1) |
| VREG `0x2161` (fuse name, `text`) | Lynx fuse name as fast packet | ✅ "Orion XS" → "Orion XS2" → "Orion XS" written from camper-c1 and read back (2026-12-16); single-frame names with 2, 3 and 4 characters written and read back (2026-12-20); 1-character names too (before this fix the component dropped VREG answers shorter than 6 bytes) |
| VREG `0x2104` (`select` `lynx_relay_mode`) | Lynx relay mode | ✅ read; write accepted with the current value (alarm relay); other modes only set from VictronConnect |
| VREG `0x0090` (`switch` `bluetooth`) | Lynx Bluetooth on/off | ✅ switched off and on again from camper-c1, read back each time (2026-12-18) |
| VREG `0x0200` | device mode (`text_sensor` only) | ⚠️ read only on purpose: "off" opens the contactor and disconnects the battery, there is no switch preset for it |
| VREG `0x010E` | identify (`switch`) | ❌ read OK, write rejected with `0x8102` |
| VREG `0x0100` / `0x0102` / `0x010A` | product id / firmware / serial number | ✅ `0xA3E5` / `v1.18` / via fast packet (2026-12-15) |
| VREG `0x0120` | uptime | ✅ broadcast **by the BMS itself** about every 2 s |
| VREG `0xED8D` / `0xED8F` | channel voltage / current | ✅ (0.01 V / 0.1 A) |
| VREG `0x0370`–`0x0372` | documented BMS flags/state/errors | ❌ NACK `0x8001` (not supported) |
| VREG `0x0382` | mid-point voltage | ❌ NACK `0x8001` |
| VREG `0xEDEC` / `0xED8E` | battery temperature / channel power | ❌ no value |
| Group request `0x0300`/`0xFFE0` | whole history with one frame | ✅ |
| Group request `0x0370`/`0xFFFC` | only unsupported registers | ✅ NACK, falls back to single requests |
| Group request `0x0380`/`0xFFF8` | `0x0382` + `0x0385` | ⚠️ no answer, falls back to single requests after two cycles |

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
  pin 7 — CAN H  ──────────────── CANH
  pin 8 — CAN L  ──────────────── CANL
  pin 3 — GND    ──────────────── GND
                                  VCC ── 3.3 V
                                  TXD ── ESP32 GPIO5
                                  RXD ── ESP32 GPIO4
```

| RJ45 pin | Function |
|---|---|
| 7 | CAN H |
| 8 | CAN L |
| 3 | GND |
| all others | leave open and insulated, they can carry a supply voltage |

Earlier versions of this page named pins 1 and 2 for CAN H/L, that was wrong. Source: Victron,
[VE.Can to CAN-bus BMS cable](https://www.victronenergy.com/live/battery_compatibility:can-bus_bms-cable),
column "Victron VE.Can side".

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
| `vreg_timeout` | 3 × poll interval, at least `60s` | A VREG not received for this long although the BMS is online → its value becomes unknown (`0s` = off). Lower it for DVCC inputs, e.g. `20s` |
| `address` | `0x40` | Own CAN address, claimed via ISO address claim and moved on conflicts |
| `bms_address` | auto | Fix the BMS address instead of auto-discovery. **Required for everything that writes** (`switch`, `number`, `select`, `text`, `button`), so that no other device on the bus is changed; also for several batteries/shunts on one bus. The log shows it: `Discovered BMS at CAN address 0x29` |
| `group_requests` | `false` | Fetch neighbouring VREGs with **one** masked request (experimental, see below) |
| `dump_frames` | `false` | Log every received frame (tag `victron_vecan.frame`, level INFO), VREGs decoded — for reverse engineering, e.g. what a GX requests from the BMS |

**Deprecated hub keys:** `state_of_charge_vreg`, `time_to_go_vreg`, `cumulative_ah_drawn` and
`history_min_voltage` still work but log a warning at build time. Use the sensor platform instead
(`type: state_of_charge`, `time_to_go`, `cumulative_ah_drawn`, `min_voltage`). The hub keys
`min_cell_voltage` and `max_cell_voltage` (VREG `0x0385`) have been removed: the Lynx Smart BMS does
not support the register. Other devices can read it with
`register: 0x0385, multiplier: 0.01, value_offset: 0` (min) or `2` (max).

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
    add: 0                       # added after the multiplier (-273.15 for 0.01 K -> °C)
    name: "Charge off reason"

text_sensor:
  - platform: victron_vecan      # device state (0x0201) as text: "Bulk", "Float", "Fault", ...
    name: "BMS State"
  - platform: victron_vecan
    type: firmware_version       # device_state | bms_state | device_mode | firmware_version | serial_number | product_id | bms_error | bms_alarms
    name: "BMS Firmware"
  - platform: victron_vecan
    type: error_history          # Lynx: last errors, index 1 (newest) ... 4
    index: 1
    name: "BMS Last Error"
  - platform: victron_vecan
    type: fuse_name              # Lynx distributor fuse name, distributor A-D, fuse 1-4
    distributor: A
    fuse: 1
    name: "Fuse A1 Name"

binary_sensor:
  - platform: victron_vecan
    type: allowed_to_charge      # one bit of a bit field, see table below
    name: "Allowed to charge"
  - platform: victron_vecan
    register: 0x2100             # any bit of any VREG
    bit: 7
    name: "BMS flag bit 7"
```

| `type` | Register | Value |
|---|---|---|
| `state_of_charge` | `0x0FFF` | SoC, 0.01 % |
| `time_to_go` | `0x0FFE` | time to go, min |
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
| `low_aux_voltage_alarms` / `high_aux_voltage_alarms` | `0x030C` / `0x030D` | number of auxiliary (starter) voltage alarms |
| `min_aux_voltage` / `max_aux_voltage` | `0x030E` / `0x030F` | lowest / highest auxiliary voltage, V |
| `battery_count` / `cells_per_battery` / `batteries_parallel` / `batteries_series` | `0x0380` (offset 0–3) | battery configuration (NG batteries only according to the document) |
| `channel_voltage` / `channel_current` | `0xED8D` / `0xED8F` | DC channel 1: V (0.01 V) / A ² |
| `current_offset` | `0x1034` | current offset, ADC counts (diagnostic) |
| `uptime` | `0x0120` | time since boot, s (diagnostic) |
| `device_state` | `0x0201` | device state (code) |
| `consumed_ah` | `0xEEFF` | consumed Ah, negative = taken from the battery ³ |
| `bms_alarms` | `0x2107` | deprecated: a sensor value (float) loses the lowest bits, use the `text_sensor` type `bms_alarms` ³ |
| `charge_voltage_limit` / `discharge_voltage_limit` | `0x0390` / `0x0392` | DVCC voltage limits of the BMS, V ¹ |
| `charge_current_limit` / `discharge_current_limit` | `0x0391` / `0x0393` | DVCC current limits of the BMS, A ¹ |

¹ Not in the public document; broadcast by a Lynx Smart BMS about every 5 s and checked against
what a GX device passes on to a Multiplus (see [docs/VREG.md](docs/VREG.md#dvcc-limits)). Usable as
inputs for DVCC without a GX, e.g. the `dvcc` option of esphome-vebus: complete configurations and
wiring in [esphome-victron-examples](https://github.com/GitNik1/esphome-victron-examples). The same limits are repeated
in `0x2015` (charge current limit, documented under "Dynamic Charger Control") and the undocumented
`0x2001`/`0x2017`.

² A Lynx Smart BMS broadcasts `0xED8D`/`0xED8F` on its own (capture 2026-12-14).

³ Not in the public document; the Lynx Smart BMS broadcasts them on its own, `consumed_ah` matches
the GX (capture 2026-12-15, [docs/VREG.md](docs/VREG.md)).

**Binary sensor presets** (`binary_sensor`, `type:`):

| Register | `type` |
|---|---|
| `0x2100` BMS flags (register list) | `allowed_to_charge` (bit 25), `allowed_to_discharge` (bit 26), `low_soc_warning` (bit 21, Lynx) |
| `0x2107` Lynx alarm fields | `lynx_any_alarm` (any 2-bit field = `10`), `lynx_alarm_field_5`, `lynx_alarm_field_6` |
| `0x2152` Lynx fuse states, distributor A | `fuse_a1_in_use` … `fuse_a4_in_use`, `fuse_a1_blown` … `fuse_a4_blown` |

The Lynx presets come from tests on a Lynx Smart BMS (docs/VREG.md "Low SoC alarm and status bit
fields"): raising the low SoC warning above the SoC set `0x2100` bit 21 and switched the `0x2107`
fields 5 and 6 from `01` (OK) to `10` (active) — which of the two is the low SoC alarm is not known
yet. `0x2152` has 2 bits per fuse: `10` = in use, `01` = not in use (checked); `11` for "blown" is
an assumption, so `fuse_aN_blown` is unverified.

Custom fields: `width` (bits, default 1), `on_value` (default 1) and `any_field` (any field of that
width from `bit` up matches), e.g. `register: 0x2107, bit: 0, width: 2, on_value: 2, any_field: true`.

For the errors of a Lynx Smart BMS use the `text_sensor` `type: bms_error` (`0x2101`); it rejects the
documented Lynx Ion error flags `0x0372`.

**Text sensor types:** `device_state` (`0x0201`, default), `firmware_version` (`0x0102`, e.g. `v3.02`),
`serial_number` (`0x010A`), `product_id` (`0x0100`, Victron product id as hex), `bms_state`
(`0x2102`: Initializing, Running, Error, Standby, Shutting Down), `device_mode` (`0x0200`: Charger
Only, Inverter Only, On, Off, Eco), `bms_error`
(`0x2101`, Lynx BMS error as a GX shows it, e.g. `#0 No error`, `#25 Pre-charge error`). Firmware,
serial number and product id are polled until they arrive, then no longer.

`bms_error` takes its texts from the documented Lynx Ion error flags (`0x0372`): a GX numbers the
Lynx Smart BMS errors the same way (#25 pre-charge error, #26 safety contactor error). Codes without
a known text are shown as the bare number (`#30`). Checked on a Lynx Smart BMS with code 0 only.

Two more types for a Lynx Smart BMS (registers not in the public document, found with a register
scan, see [docs/VREG.md](docs/VREG.md)):

| `type` | Options | Registers | Example |
|---|---|---|---|
| `error_history` | `index: 1`–`4` (1 = newest) | code byte n of `0x2110`, time `0x2115`–`0x2118`, uptime `0x0120` | `#25 Pre-charge error, 258 d 17 h ago` |
| `fuse_name` | `distributor: A`–`D`, `fuse: 1`–`4` | `0x2160` + 4 × distributor + fuse − 1 (string) | `Kleinverteiler` |

The Lynx stores the time of an error as its uptime at that moment, so `error_history` shows the age
("… ago") instead of a date, and leaves it out when there is no time stamp or the Lynx restarted
since. Checked on a Lynx Smart BMS (firmware v1.18): errors #25, #25, #26, #26, the first two at
the times VictronConnect shows. `fuse_name` is polled until it arrives, like the serial number;
only distributor A was checked on a device. String registers (`fuse_name`, `serial_number`, the
model name) are always requested on their own, also with `group_requests: true`, because a masked
request makes the Lynx send every string of the block at once.

Registers and units are taken from Victron's *VE.Can registers* document. Only registers with a
configured sensor are polled. Registers the device rejects as not supported (NACK `0x80xx`) are dropped from polling with a warning
in the log; other NACK codes (e.g. a rejected write) do not stop polling. Values carrying the
type's "not available" marker set the sensor to unknown (e.g. time to go while charging). Rejections are logged with their meaning (e.g.
`0x8300 (invalid value / not allowed)`).

### BMS relay as a switch

```yaml
switch:
  - platform: victron_vecan
    name: "BMS Relay"
    force_remote_mode: true      # default
```

- Switches the programmable relay via VREG `0x034E` (0 = open, 1 = closed).
- **Not for a Lynx Smart BMS:** it rejects `0x034E` and `0x034F` (NACK `0x8001`, test 2026-12-16).
  This switch and the `relay_mode` select only fit devices with these documented relay registers.
- `0x034E` only works in relay mode "remote control" (`0x034F` = 2). With `force_remote_mode: true`
  the component sets the mode to 2 before closing the relay. **This replaces the relay's previous
  function (e.g. alarm relay).**
- The state shown is the one **reported by the BMS**, not the requested one. If the BMS rejects the
  command or is offline, the switch reverts.
- `restore_mode` defaults to `DISABLED`: the relay is never switched on boot.

More on/off settings via `type:` (state read back from the BMS, `restore_mode: DISABLED`):

| `type` | Register | Meaning |
|---|---|---|
| `relay` (default) | `0x034E` | programmable relay, see above |
| `relay_invert` | `0x034D` | invert the relay (not in relay mode 2 or 3) |
| `fuse_blown_alarm` | `0x0330` | enable the fuse blown alarm |
| `fuse_blown_relay` | `0x0360` | fuse blown switches the relay |
| `identify` | `0x010E` | identification mode (device blinks/beeps) |
| `bluetooth` | `0x0090` bit 0 | Bluetooth interface on/off (BMV HEX protocol "Bluetooth mode"). Off locks VictronConnect out over Bluetooth; switch it on again over VE.Can |
| `pre_alarm` | `0x2103` bit 0 | Lynx Smart BMS: pre-alarm ("Voralarm") |
| `alarm_relay_continuous` | `0x2103` bit 1 | Lynx: alarm relay mode continuous (off = intermittent) |
| `discharge_limit_on_pre_alarm` | `0x2103` bit 3 | Lynx: discharge current limit on pre-alarm (DVCC) |
| `current_direction_reversed` | `0x2103` bit 7 | Lynx: current direction reversed (batteries on the right side of the BMS) — only change it when the wiring requires it |

The `0x2103` switches are bits of one Lynx settings register (not in the public document, found by
changing each setting in VictronConnect and capturing the GX's write, see
[docs/VREG.md](docs/VREG.md)). A switch writes the register read-modify-write: the
hub requests the current value first and writes when the answer arrives, one write at a time, so
several switches changed at once and changes made in VictronConnect do not overwrite each other. If
the BMS does not answer, nothing is written (warning in the log). Checked: the GX writes
exactly these bits (`0x01`, `0x02`, `0x08`, `0x80`); a write by the component was tested with
`pre_alarm` (on and off, the other bits stayed unchanged).

### Relay mode (select)

```yaml
select:
  - platform: victron_vecan
    type: relay_mode             # 0x034F
    name: "BMS Relay Mode"
  - platform: victron_vecan      # any un8 enum register, here with own labels
    name: "BMS Relay Mode (own labels)"
    register: 0x034F
    options:
      0: "Alarm"
      2: "Remote controlled"
      3: "Off"
```

`relay_mode` options: Alarm, Charger, Remote, Always Open, Inverter Normal Operation, Battery Low,
Fan Active, Indicator. Custom options use the values 0–254 (`0xFF` means "not available"). The
option shown is the one the BMS reports back. `write_length` (1, 2 or 4, default 1) sets how many
bytes a write sends.

**Lynx Smart BMS:** use `type: lynx_relay_mode` (`0x2104`, written with 4 bytes like a GX does):
Alarm relay (0), Alternator ATC (1), Indicator lamp (2). Found by changing the mode in
VictronConnect (0 and 2 captured, 1 follows from the order and was not set, because in that mode the
relay closes while the contactor is closed). The Lynx rejects `0x034F`, so `relay_mode` does not
work there.

> [!CAUTION]
> Do not build a `select` for the device mode (`0x0200`) of a Lynx Smart BMS: "Off" opens the
> contactor and disconnects the battery from the whole system, including this ESP.

### Fuse names (text)

```yaml
text:
  - platform: victron_vecan
    distributor: A               # A–D
    fuse: 1                      # 1–4
    name: "Fuse A1 Name"
```

Writable name of a Lynx distributor fuse (`0x2160` + 4 × distributor + fuse − 1). Names of up to 4
characters are written as one VREG frame, longer ones (up to 32) as a VREG fast packet addressed to
the BMS, exactly as a GX does it; the name is then read back from the BMS. An empty name means
"fuse not in use" in VictronConnect. Read-only alternative: `text_sensor` `type: fuse_name`.

### Commands (button)

```yaml
button:
  - platform: victron_vecan
    type: synchronize            # zero_current | synchronize | clear_history | acknowledge_alarm | restore_defaults
    name: "BMS Synchronize"
```

| `type` | Register | Effect |
|---|---|---|
| `zero_current` | `0x1029` | zero current calibration — only with no load and no charger! |
| `synchronize` | `0x102C` | synchronize the battery monitor (SoC = 100 %) |
| `clear_history` | `0x1030` | clear all history values |
| `acknowledge_alarm` | `0x031F` | acknowledge the active alarm (it stays active while the condition lasts) |
| `restore_defaults` | `0x0004` | **all settings back to factory defaults** (except the network address). Only with `allow_factory_reset: true`, otherwise the configuration is rejected |

The commands are sent without payload; the BMS answer (ACK or the NACK with its meaning) is logged.
None of the commands has been tested on a Lynx Smart BMS yet. `entity_category` is `config`.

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
  - platform: victron_vecan
    type: high_temperature_relay_set   # 0x035C, 0.01 K shown in °C
    name: "High temperature relay"
```

- The value shown is always the one the BMS reports back (after a write and in every poll cycle).
  A rejected write reverts the value and logs the error code.
- Presets (from the VE.Can document):
  - Battery monitor (`0x0FFF`, `0x1000`–`0x1009`): `state_of_charge`, `capacity`, `charged_voltage`,
    `charged_current`, `charged_detection_time`, `charge_efficiency`, `peukert_coefficient`,
    `current_threshold`, `average_time_to_go`, `low_soc`, `low_soc_clear`.
  - Alarms (`0x0320`–`0x0329`), each as `<name>_set` / `<name>_clear`: `low_voltage_alarm`,
    `high_voltage_alarm`, `low_aux_voltage_alarm`, `high_aux_voltage_alarm` (V), `low_soc_alarm` (%).
  - Relay (`0x100A`/`0x100B`, `0x0350`–`0x035F`): `relay_minimum_on_time`, `relay_off_delay` (min) and
    as `<name>_set` / `<name>_clear`: `low_voltage_relay`, `high_voltage_relay`,
    `low_aux_voltage_relay`, `high_aux_voltage_relay`, `low_soc_relay`, `low_temperature_relay`,
    `high_temperature_relay`, `high_internal_temperature_relay`.
  - An alarm or relay condition is disabled when both its set and clear value are 0.
  - Lynx Smart BMS DVCC settings (not in the document, see [docs/VREG.md](docs/VREG.md)):
    `absorption_time` (`0xEDF9`, h), `repeated_absorption_interval` (`0xEDF8`, days),
    `soc_threshold` (`0x210B`, %, "SoC threshold" in VictronConnect), `parallel_batteries`
    (`0x0387`, number of parallel battery strings). Read values checked against VictronConnect
    (2 h, 30 days, 70 %, 1); writing tested from camper-c1 for all four (changed and restored).
  - On a Lynx Smart BMS `low_soc` (`0x1008`) is the "discharge floor" and `low_soc_clear`
    (`0x1009`) the "low SoC warning" of VictronConnect (confirmed by changing them there).
  - A Lynx Smart BMS has none of the alarm/relay thresholds (`0x0320`–`0x0362`) and no charge
    efficiency or Peukert setting (`0x1004`/`0x1005`): VictronConnect shows none of them and a
    register scan got no answer (not checked with single requests), so these presets most likely only
    fit other devices (e.g. a battery monitor).
- `add` (default 0) is added after the multiplier; temperature presets use `-273.15` because the
  registers store 0.01 K.
- `off_value`: value shown and entered for the register value 0 (= disabled). The temperature presets
  use their `min_value` for it: `-41` °C means "off". Not tested on a device.
- Preset `min_value`/`max_value` are UI limits (from the document where it gives a range, generous
  otherwise) and can be overridden. The presets written on a Lynx Smart BMS so far are in the test table above; all others are untested.
- `entity_category` is `config`.

---

## How it works on the bus

- **Address claim:** before its first frame the component claims its address (PGN 60928) with an
  ISO NAME: manufacturer code 2046 (unassigned), industry group 4 (marine), device class 120 /
  function 130 (display) like Victron's own GX interface, identity derived from the MAC. If another
  node wins a conflict, it moves to the next free address. It answers ISO requests for PGN 60928.
- **Requests to the component:** a VREG request or command addressed to the component is answered
  with NACK `0x8000` (no VREG support), as Victron's document requires as a minimum. A GX asks
  every node for `0xDF01` after starting.
- **Fast packets:** several fast packets of one sender that arrive interleaved (different sequence
  ids, e.g. a Lynx answering a request for a whole register page) are reassembled separately.
- **Own product information:** on an ISO request for PGN 126996 the component sends its product
  information (fast packet): model "ESPHome victron_vecan", software = ESPHome version, model
  version = the ESPHome node name, serial number = the MAC. A GX then lists it with that name under
  VE.Can devices instead of "undefined".
- **BMS frames only:** battery PGNs and VREGs from other nodes (second battery, shunt, MPPT) are
  ignored. With several batteries set `bms_address` and use one `victron_vecan` block with its own
  `address` per battery (a list under `victron_vecan:`; the platforms then need `victron_vecan_id`):

  ```yaml
  victron_vecan:
    - {id: bms_1, canbus_id: vecan_bus, bms_address: 0x29, address: 0x40}
    - {id: bms_2, canbus_id: vecan_bus, bms_address: 0x2A, address: 0x41}
  ```
- **Polling:** once per `vreg_poll_interval` every configured VREG is requested (50 ms apart). A
  register the BMS has broadcast within the last half interval is skipped. If a cycle takes longer than
  the interval (more than about 20 registers per second), it is finished first (warning in the log).
- **Group requests** (`group_requests: true`): when several configured registers lie in one aligned
  block (e.g. the history `0x0300`–`0x0311`), the component requests the block with a mask
  (`0x0300`/`0xFFE0`) instead of each register on its own. A block is only used when at least a
  quarter of it are wanted registers. If the device does not answer a group twice or rejects it, the
  group falls back to single requests for good (warning in the log). A register missing from the
  answer is additionally requested on its own in the next cycle. Works on a Lynx Smart BMS 500 (firmware
  v1.18, see the test table); still off by default until more devices are tested.
- **Static values** (firmware, serial number, product id) are polled until they arrive.
- **Product name:** requested via ISO request (PGN 59904) for PGN 126996 every 30 s and via VREG
  `0x010B` (model name, fast packet) until one of them answers.
- **BMS timeout:** without frames for `bms_timeout`, all values become unknown, the BMS address is
  forgotten and everything is requested again once it comes back.
- **VREG timeout:** a single register that stops arriving (`vreg_timeout`) becomes unknown too. Static
  values are excluded; `switch` and `select` have no unknown state and keep the last one.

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
127508/127506/127501, NMEA strings, fast-packet reassembly (incl. lost frames), the receive tracker,
firmware version format, VACK codes and the group planner.

```bash
C=components/victron_vecan
g++ -std=gnu++20 -Wall -Wextra -Werror -fsanitize=address,undefined -I tests/stubs tests/test_hub.cpp \
  $C/victron_vecan.cpp $C/number/*.cpp $C/sensor/*.cpp $C/switch/victron_vecan_vreg_switch.cpp \
  $C/text_sensor/*.cpp -o test_hub && ./test_hub
```

Covers the hub and platform logic against small ESPHome stand-ins (`tests/stubs`): bit field writes,
fuse names, NACKs, polling, transmission errors,
"not available" values, VREG timeout.

The CI additionally builds [`test/test-esp32.yaml`](test/test-esp32.yaml) (every option and platform)
and [`test/test-esp32-minimal.yaml`](test/test-esp32-minimal.yaml) (hub only) and
[`test/test-esp32-two-hubs.yaml`](test/test-esp32-two-hubs.yaml) (two batteries).

---

## Roadmap

- [x] BMS relay as switch, generic VREG sensors, device state as text, settings as number
- [x] Fast-packet VREGs, product name via ISO request and VREG `0x010B`
- [x] ISO address claim, fixed BMS address for several batteries
- [x] CI: host tests, full and minimal build, weekly, early warning against ESPHome dev
- [x] All documented battery monitor, alarm and relay settings as presets; commands as buttons,
  relay mode as select, documented BMS bit fields as binary sensors, firmware/serial/product id
- [x] Number, switch and text writes tested on a Lynx Smart BMS
- [ ] Test on a Lynx Smart BMS: buttons; relay switching needs another device (the Lynx rejects `0x034E`)
- [x] Group requests with a mask (`group_requests`, experimental)
- [x] Group requests tested on a Lynx Smart BMS 500
- [x] Meaning of `0x2102` (BMS state, `text_sensor` `bms_state`)
- [ ] Meaning of the single `0x2107` alarm fields and of the GX registers `0x200E`/`0x201C` — not publicly documented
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
