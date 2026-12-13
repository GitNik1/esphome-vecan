# esphome-vecan

![Build](https://github.com/GitNik1/esphome-vecan/actions/workflows/build.yml/badge.svg)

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

Dazu Plattformen für weitere VREGs (`sensor`, `text_sensor`), das BMS-Relais (`switch`) und
Einstellungen (`number`) — siehe [Installation](#installation).

---

## Getestet: Lynx Smart BMS 500

Stand 13.12.2026, Lynx Smart BMS 500 (nicht NG) mit einer 12-V-Batterie (200 Ah),
ESP32-S3, ESPHome 2026.11.

| Quelle | Wert | Ergebnis |
|---|---|---|
| PGN 127508 | Spannung, Strom | ✅ |
| PGN 127508 | Temperatur | ❌ BMS sendet „nicht verfügbar“ |
| PGN 127506 | SoC (1 %) | ✅ |
| PGN 127506 | Restlaufzeit | ✅ beim Laden „nicht verfügbar“ (normal) |
| PGN 127501 | Schütz, Alarm, Unter-/Überspannung | ✅ plausible Werte |
| PGN 126996 | Product Name („Lynx Smart BMS 500“) | ✅ per ISO-Request bzw. VREG `0x010B` |
| VREG `0x0201` | Gerätezustand („Bulk“ beim Laden) | ✅ |
| VREG `0x0FFF` / `0x0FFE` | SoC 0,01 % / Restlaufzeit | ✅ SoC sendet das BMS **von selbst** ca. 1×/s |
| VREG `0x2100` | BMS-Flags, Bit 25/26 Laden/Entladen erlaubt | ✅ |
| VREG `0x0300`–`0x0302` | tiefste/letzte/mittlere Entladung | ✅ (negativ = entnommen) |
| VREG `0x0303`, `0x0304`, `0x0309` | Ladezyklen, Vollentladungen, Synchronisationen | ✅ |
| VREG `0x0305`–`0x0307` | entnommene Ah, min./max. Spannung | ✅ |
| VREG `0x0308` | Sekunden seit Vollladung | ✅ sendet das BMS **von selbst** ca. 1×/s |
| VREG `0x0310` / `0x0311` | entladene / geladene Energie | ✅ |
| VREG `0x030A` / `0x030B` | Anzahl Unter-/Überspannungsalarme | ❌ nicht unterstützt |
| VREG `0x0385` | Min/Max-Zellspannung | ❌ keine Antwort |
| VREG `0x034E` / `0x034F` | Relais | ⚠️ Lesen ✅, Schalten noch nicht getestet |
| VREG `0x1000`–`0x1009` | Batterie-Einstellungen (`number`) | ⚠️ nicht getestet |

Einzelzellspannungen liefert der (nicht-NG) Lynx Smart BMS über VE.Can nicht — die Lithium-Smart-
Batterien melden ihm nur Freigabe-/Alarmsignale. Zellspannungen gibt es nur per Bluetooth direkt
von der Batterie.

**Tipp:** Von selbst gesendete Werte (SoC, Sekunden seit Vollladung) kommen ca. jede Sekunde. In der
eigenen Config mit Filtern drosseln, z. B. `- or: [delta: 0.1, throttle: 60s]` bzw. `- throttle: 60s`.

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

### Optionen

| Option | Standard | Beschreibung |
|---|---|---|
| `canbus_id` | — | ID der `canbus`-Komponente (Pflicht) |
| `vreg_poll_interval` | `10s` | Pro Intervall wird jedes konfigurierte VREG einmal abgefragt (50 ms Abstand) |
| `bms_timeout` | `30s` | Ohne Frames vom BMS so lange → alle Werte „unbekannt“ (`0s` = aus) |
| `address` | `0x40` | Eigene CAN-Adresse; wird per ISO Address Claim (PGN 60928) beansprucht und bei Konflikt automatisch gewechselt |
| `bms_address` | auto | BMS-Adresse fest vorgeben statt automatisch zu erkennen (mehrere Batterien/Shunts am Bus) |

**Veraltet:** `state_of_charge_vreg`, `time_to_go_vreg`, `min_cell_voltage`, `max_cell_voltage`,
`cumulative_ah_drawn` und `history_min_voltage` im Hub funktionieren weiter, erzeugen beim Build aber
eine Warnung. Neu bitte über die Sensor-Plattform (`type: state_of_charge`, `time_to_go`,
`min_cell_voltage`, `max_cell_voltage`, `cumulative_ah_drawn`, `min_voltage`).

### Netzwerk-Verhalten

- **Address Claim:** Vor dem ersten eigenen Frame beansprucht die Komponente ihre Adresse
  (NAME: Hersteller-Code 2046 „unassigned“, Industry Group 4 Marine, Device Class 120 / Function 130
  „Display“ wie Victrons GX-Hauptschnittstelle; Identity aus der MAC). Gewinnt ein anderes Gerät den
  Konflikt, wechselt sie auf die nächste freie Adresse. Auf ISO-Requests nach PGN 60928 antwortet sie.
- **Nur BMS-Frames:** Batterie-PGNs und VREGs anderer Knoten (zweite Batterie, Shunt, MPPT) werden ignoriert.
  Mit mehreren Batterien `bms_address` setzen und pro Batterie einen eigenen `victron_vecan`-Block
  mit eigener `address` anlegen.
- **Fast-Packet-VREGs** (PGN 0x1EF00) werden zusammengesetzt, z. B. `0x010B` Model Name (string32).
- **Keine doppelten Abfragen:** Ein Register, das das BMS innerhalb des halben Abfrage-Intervalls
  von selbst gesendet hat, wird in der aktuellen Runde nicht angefragt.

### BMS-Relais als Schalter

```yaml
switch:
  - platform: victron_vecan
    name: "BMS Relay"
    force_remote_mode: true   # Standard
```

- Schaltet das programmierbare Relais über VREG `0x034E` (0 = offen, 1 = geschlossen).
- `0x034E` wirkt nur im Relais-Modus „Remote“ (`0x034F` = 2). Mit `force_remote_mode: true`
  setzt die Komponente den Modus vor dem Schließen auf 2, falls das BMS etwas anderes meldet.
  Achtung: Damit übernimmt der Schalter das Relais, die bisherige Funktion (z. B. Alarm) ist dann aus.
- Der Zustand kommt **vom BMS** (Rückmeldung per Broadcast und Abfrage im Poll-Zyklus), nicht aus
  dem Wunschwert. Lehnt das BMS ab oder ist es offline, springt der Schalter zurück.
- `restore_mode` ist standardmäßig `DISABLED`: Beim Booten wird das Relais nie geschaltet.
- Schreibbefehle gehen gezielt an die BMS-Adresse; vor der ersten BMS-Nachricht ist Schalten nicht möglich.

### Weitere VREGs als Sensoren

Jedes VREG lässt sich als Sensor abfragen — per Vorlage (`type:`) oder frei (`register:`):

```yaml
sensor:
  - platform: victron_vecan
    type: charge_cycles          # Vorlage: Register, Typ, Faktor, Einheit vorbelegt
    name: "Ladezyklen"
  - platform: victron_vecan
    register: 0xEC47             # beliebiges VREG
    data_type: un16              # un8 | un16 | sn16 | un32 | sn32
    multiplier: 1.0
    value_offset: 0              # Byte-Position im Register (mehrteilige Register)
    name: "Charge off reason"

text_sensor:
  - platform: victron_vecan      # Gerätezustand (0x0201) als Klartext
    name: "BMS Zustand"
```

| `type` | Register | Wert |
|---|---|---|
| `state_of_charge` | `0x0FFF` | SoC, 0,01 % |
| `time_to_go` | `0x0FFE` | Restlaufzeit, min |
| `min_cell_voltage` / `max_cell_voltage` | `0x0385` (Offset 0 / 2) | Zellspannung, V — vom Lynx Smart BMS im Test nicht beantwortet |
| `deepest_discharge` | `0x0300` | tiefste Entladung, Ah |
| `last_discharge` | `0x0301` | letzte Entladung, Ah |
| `average_discharge` | `0x0302` | mittlere Entladung, Ah |
| `charge_cycles` | `0x0303` | Ladezyklen |
| `full_discharges` | `0x0304` | Vollentladungen |
| `cumulative_ah_drawn` | `0x0305` | entnommene Ah gesamt |
| `min_voltage` / `max_voltage` | `0x0306` / `0x0307` | niedrigste/höchste Batteriespannung, V |
| `seconds_since_full_charge` | `0x0308` | Sekunden seit Vollladung |
| `synchronizations` | `0x0309` | automatische Synchronisationen |
| `low_voltage_alarms` / `high_voltage_alarms` | `0x030A` / `0x030B` | Anzahl Alarme |
| `discharged_energy` / `charged_energy` | `0x0310` / `0x0311` | Energie, kWh |
| `capacity` | `0x1000` | Batteriekapazität, Ah |
| `charged_voltage` | `0x1001` | Ladeschlussspannung, V |
| `device_state` | `0x0201` | Gerätezustand (Code) |
| `bms_error` / `bms_state` | `0x2101` / `0x2102` | Rohcode (Bedeutung nicht öffentlich) |

Quelle der Register und Einheiten: *VE.Can-registers-public.pdf*. Welche davon der Lynx Smart BMS
tatsächlich beantwortet, ist nicht dokumentiert. Nicht unterstützte Register lehnt das BMS ab;
sie werden dann nicht mehr abgefragt (Warnung im Log), der Sensor bleibt leer.
Werte mit dem „nicht verfügbar“-Marker des Typs (z. B. `0xFFFF` bei un16) werden nicht veröffentlicht.

### Einstellungen schreiben (number)

```yaml
number:
  - platform: victron_vecan
    type: capacity               # Vorlage
    name: "Batteriekapazität"
  - platform: victron_vecan      # frei
    register: 0x0350
    data_type: sn16
    multiplier: 0.01
    min_value: 0
    max_value: 70
    step: 0.01
    name: "Low voltage relay set"
```

- Angezeigt wird immer der Wert, den das BMS zurückmeldet (nach dem Schreiben und in jedem Poll-Zyklus).
  Lehnt das BMS ab, springt die Anzeige zurück und das Log nennt den Fehlercode.
- Vorlagen (alle aus „Battery settings“ der VE.Can-Doku): `state_of_charge`, `capacity`, `charged_voltage`,
  `charged_current`, `charged_detection_time`, `charge_efficiency`, `peukert_coefficient`,
  `current_threshold`, `average_time_to_go`, `low_soc`, `low_soc_clear`.
- `min_value`/`max_value` der Vorlagen sind UI-Grenzen (aus der Doku, wo sie welche nennt, sonst großzügig)
  und lassen sich überschreiben. Ob der Lynx Smart BMS diese Register beschreiben lässt, ist nicht getestet.
- `entity_category` ist `config`.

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
| 1–2  | Spannung | × 0.01 V |
| 3–4  | Strom (signed) | × 0.1 A |
| 5–6  | Temperatur | × 0.01 K − 273.15 |
| 7    | SID | — |

#### PGN 127506 — DC Detailed Status (Fast-Packet, 11 Byte)
| Byte | Inhalt | Skalierung |
|------|--------|------------|
| 0    | SID | — |
| 1    | Instance | — |
| 2    | DC Type | — |
| 3    | State of Charge | 1 % |
| 4    | State of Health | 1 % |
| 5–6  | Time Remaining | 1 min (60 s/Bit) |
| 7–8  | Ripple Voltage | × 0.001 V |
| 9–10 | Remaining Capacity | Ah |

Feldreihenfolge laut [canboat](https://canboat.github.io/canboat/canboat.html).

#### PGN 127501 — Switch Bank Status
| Bits | Inhalt |
|------|--------|
| 0–1  | Contactor (1 = geschlossen) |
| 2–3  | Alarm |
| 4–5  | Unterspannungsalarm |
| 6–7  | Überspannungsalarm |

#### PGN 126996 — Product Information (Fast-Packet, 134 Byte)
| Byte | Inhalt |
|------|--------|
| 0–1   | NMEA 2000 Version |
| 2–3   | Product Code |
| 4–35  | Model ID (ASCII, wird als `product_name` veröffentlicht) |
| 36–67 | Software-Version (ASCII, nur im Log) |
| 100–131 | Seriennummer (ASCII, nur im Log) |

Viele Geräte senden diese PGN nur auf Anfrage. Ist `product_name` konfiguriert, fragt die
Komponente auf zwei Wegen, bis einer antwortet:
- **ISO-Request (PGN 59904)** nach PGN 126996 — sobald das BMS erkannt ist, danach alle 30 s.
  Eine Ablehnung (ISO-Acknowledgement, PGN 59392) wird geloggt.
- **VREG `0x010B` Model Name** (string32, Fast Packet) im normalen Poll-Zyklus.

Nach dem ersten Treffer wird nicht mehr gefragt; nach einem BMS-Ausfall neu.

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
| Min. Zellspannung | `min_cell_voltage` | `0x0385` | V, aktuell (am Lynx Smart BMS noch unbestätigt) |
| Max. Zellspannung | `max_cell_voltage` | `0x0385` | V, aktuell (am Lynx Smart BMS noch unbestätigt) |
| Entnommene Ah gesamt | `cumulative_ah_drawn` | `0x0305` | Ah, Historie |
| Min. Batteriespannung | `history_min_voltage` | `0x0306` | V, Historie |
| Laden erlaubt | `allow_charge` | `0x2100` Bit 25 | Binary (Bitlage unbestätigt) |
| Entladen erlaubt | `allow_discharge` | `0x2100` Bit 26 | Binary (Bitlage unbestätigt) |

Abgefragt werden nur Register, deren Sensor konfiguriert ist. Lehnt das BMS ein
Register ab (NACK `0x8000`), wird es aus der Abfrage genommen und im Log gewarnt.

## Weiterentwicklung / TODO

- [x] BMS-Relais als Switch (0x034E/0x034F)
- [x] Generische VREG-Sensoren mit Vorlagen, Gerätezustand als Text
- [x] Einstellungen schreiben (`number`-Plattform)
- [x] Fast-Packet-VREGs (PGN 0x1EF00), Product Name per ISO-Request und VREG 0x010B
- [x] ISO Address Claim (PGN 60928), feste BMS-Adresse für mehrere Batterien
- [x] CI: Host-Tests (Codec), Voll- und Minimal-Build, wöchentlich, Frühwarnung gegen ESPHome-dev
- [ ] Bedeutung von BMS-Zustand/-Fehler/-Warnungen (0x2101/0x2102/0x2107) — nicht öffentlich dokumentiert
- [ ] Weitere Geräte (Lynx Shunt VE.Can, SmartSolar MPPT CAN) — braucht Hardware zum Testen

## Tests

```bash
g++ -std=c++17 -Wall -Wextra -Werror -I components/victron_vecan tests/test_codec.cpp -o test_codec && ./test_codec
```

Prüft die gesamte Dekodierung ohne ESPHome: CAN-IDs, VREG-Typen und -Frames, ISO-Request/NAME,
PGN 127508/127506/127501, NMEA-Strings und das Zusammensetzen von Fast Packets (inkl. verlorener Frames).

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
