# esphome-vecan

ESPHome External Component for Victron Energy devices via **VE.CAN** (NMEA 2000 / J1939).

Tested with: **Lynx Smart BMS 500**

---

## Features

Reads the following data from the Lynx Smart BMS 500 via VE.CAN:

| Sensor | Type | PGN | Beschreibung |
|---|---|---|---|
| `voltage` | Sensor | 127508 | Batteriespannung (V) |
| `current` | Sensor | 127508 | Batteriestrom (A, positiv = laden) |
| `temperature` | Sensor | 127508 | Batterietemperatur (°C) |
| `state_of_charge` | Sensor | 127506 | Ladezustand (%) |
| `time_to_go` | Sensor | 127506 | Verbleibende Zeit (min) |
| `contactor` | Binary Sensor | 127501 | Schützstatus |
| `alarm` | Binary Sensor | 127501 | Allgemeiner Alarm |
| `low_voltage_alarm` | Binary Sensor | 127501 | Unterspannungsalarm |
| `high_voltage_alarm` | Binary Sensor | 127501 | Überspannungsalarm |
| `product_name` | Text Sensor | 126996 | Gerätename |

---

## Hardware

### Schaltung

```
Lynx Smart BMS 500
  VE.CAN Port (RJ45)
  Pin 1 — CAN H ─────┐
  Pin 2 — CAN L ─────┤
  Pin 3 — GND  ───┐  │
                  │  │
              SN65HVD230
              CANH ──┘  (Pin 1)
              CANL ──┘  (Pin 2)
              GND  ─────(Pin 3)
              VCC  ── 3.3V
              TXD  ── ESP32 GPIO5
              RXD  ── ESP32 GPIO4
```

### Empfohlene Komponenten

- ESP32 (jedes Board mit TWAI-Controller)
- **SN65HVD230** CAN-Bus Transceiver (3.3V-kompatibel, kein Pegelwandler nötig)
- RJ45-Kabel zum VE.CAN-Port des BMS
- 120Ω Abschlusswiderstand falls ESP32 am Ende des Busses sitzt

### VE.CAN RJ45-Pinbelegung

| Pin | Funktion |
|-----|----------|
| 1   | CAN H    |
| 2   | CAN L    |
| 3   | GND      |
| 8   | +12V (nicht verwenden) |

---

## Installation

### ESPHome YAML

```yaml
external_components:
  - source: github://GitNik1/esphome-vecan
    components: [victron_vecan]

canbus:
  - platform: esp32_can
    id: vecan_bus
    tx_pin: GPIO5
    rx_pin: GPIO4
    bit_rate: 250kbps  # VE.CAN läuft immer mit 250 kbps

victron_vecan:
  canbus_id: vecan_bus

  voltage:
    name: "Battery Voltage"
  current:
    name: "Battery Current"
  state_of_charge:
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
  product_name:
    name: "BMS Product Name"
```

Vollständiges Beispiel: [`example.yaml`](example.yaml)

---

## Protokoll-Details

### VE.CAN / NMEA 2000

VE.CAN basiert auf dem **NMEA 2000**-Standard (ISO 11783, J1939). CAN-Frames nutzen **29-Bit Extended IDs**.

Die CAN-ID kodiert:
- Bits 25–17: PGN (Parameter Group Number)
- Bits 7–0: Quell-Adresse des Geräts

### Verwendete PGNs

#### PGN 127508 — Battery Status
| Byte | Inhalt | Skalierung |
|------|--------|------------|
| 0    | Instance | — |
| 1    | SID | — |
| 2–3  | Spannung | × 0.01 V |
| 4–5  | Strom (signed) | × 0.1 A |
| 6–7  | Temperatur | × 0.01 K − 273.15 |

#### PGN 127506 — DC Detailed Status (Fast-Packet)
| Byte | Inhalt | Skalierung |
|------|--------|------------|
| 0    | SID | — |
| 1    | Connection Number | — |
| 2    | DC Type | — |
| 3    | State of Charge | × 0.4 % |
| 4–5  | Time Remaining | × 0.004 min |

#### PGN 127501 — Switch Bank Status
| Bits | Inhalt |
|------|--------|
| 0–1  | Contactor (1 = geschlossen) |
| 2–3  | Alarm |
| 4–5  | Unterspannungsalarm |
| 6–7  | Überspannungsalarm |

#### PGN 126996 — Product Information (Fast-Packet)
Enthält Gerätename, Softwareversion als ASCII-Strings.

### Fast-Packet Protokoll

PGNs > 8 Byte werden als NMEA2000 Fast-Packet übertragen:
- Frame 0: `[Seq|0x00] [TotalBytes] [6 Datenbytes]`
- Frame N: `[Seq|N] [7 Datenbytes]`

Die Komponente reassembliert diese automatisch.

---

## VREG — Proprietäre Victron-Register

Zusätzlich zu den NMEA2000-PGNs unterstützt die Komponente aktive **VREG-Abfragen** (Victron Registers) über PGN 0xEF00.  
Das ermöglicht u.a. Zellspannungen, Lade-/Entladefreigabe und höher aufgelösten SoC.

→ **[Vollständige VREG-Dokumentation](docs/VREG.md)**

### Zusätzliche VREG-Sensoren

| Sensor | YAML-Key | Register | Beschreibung |
|---|---|---|---|
| SoC (höhere Auflösung) | `state_of_charge_vreg` | `0x0FFF` | 0,01 % Auflösung |
| Time to Go | `time_to_go_vreg` | `0x0FFE` | Minuten |
| Min. Zellspannung | `min_cell_voltage` | `0x0305` | V (unbestätigt) |
| Max. Zellspannung | `max_cell_voltage` | `0x0306` | V (unbestätigt) |
| Laden erlaubt | `allow_charge` | `0x2027` | Binary |
| Entladen erlaubt | `allow_discharge` | `0x2028` | Binary |

## Weiterentwicklung / TODO

- [ ] Schreib-Zugriff (z.B. Schütz öffnen/schließen per VREG)
- [ ] Unterstützung weiterer Geräte (Lynx Shunt VE.Can, SmartSolar MPPT CAN)
- [ ] Automatische Geräte-Erkennung per PGN 60928 (Address Claim)
- [ ] Verifizierung der Lynx-spezifischen VREG-Register-IDs am realen Gerät

---

## Referenzen

- [Victron VE.Can Registers (public PDF)](https://www.victronenergy.com/upload/documents/VE.Can-registers-public.pdf)
- [Lynx Smart BMS Manual](https://www.victronenergy.com/upload/documents/Lynx_Smart_BMS/109358-Lynx_Smart_BMS-pdf-en.pdf)
- [ESPHome CAN Bus Component](https://esphome.io/components/canbus/)
- [izak/arduino-victron-canbus](https://github.com/izak/arduino-victron-canbus) — Referenz-Implementierung
- [Victron Data Communication (PDF)](https://www.victronenergy.com/upload/documents/Technical-Information-Data-communication-with-Victron-Energy-products_EN.pdf)

---

## Lizenz

MIT
