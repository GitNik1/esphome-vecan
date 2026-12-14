# esphome-vecan

![Build](https://github.com/GitNik1/esphome-vecan/actions/workflows/build.yml/badge.svg)

ESPHome-External-Component für Victron-Energy-Geräte am **VE.Can** (NMEA 2000 / J1939),
entwickelt und getestet mit dem **Lynx Smart BMS 500**.

🇬🇧 [English version](README.md)

> [!IMPORTANT]
> **Kein offizielles Produkt von Victron Energy.** Dieses Projekt steht in keiner Verbindung zu
> Victron Energy B.V. und wird von Victron weder unterstützt noch empfohlen. „Victron“, „Lynx“ und
> „VE.Can“ sind Marken ihrer Inhaber und werden hier nur zur Beschreibung der Kompatibilität genannt.

> [!WARNING]
> Die Komponente kann **in dein BMS schreiben**: das Relais schalten (`switch`), Einstellungen und den
> Ladezustand ändern (`number`). Ein falscher Wert kann Verbraucher oder Ladegeräte trennen oder den
> Batteriemonitor durcheinanderbringen. Einige Register stammen aus Community-Quellen statt aus Victrons
> öffentlicher Doku (unten markiert). Nutzung auf eigenes Risiko — siehe [MIT-Lizenz](LICENSE), keine
> Gewährleistung. Wer nur Sensoren nutzt, sendet nie Schreibbefehle.

---

## Funktionen

- **Batteriedaten**, die das BMS sendet (NMEA-2000-PGNs): Spannung, Strom, Temperatur, Ladezustand,
  Restlaufzeit, Schütz- und Alarmzustände, Gerätename
- **Victron-Register (VREGs)** per Abfrage über PGN 0xEF00: SoC mit 0,01 %, Lade-/Entladefreigabe,
  Historie (Zyklen, tiefste Entladung, Energie, …), Gerätezustand — jedes Register lässt sich über die
  generische `sensor`-Plattform lesen
- **BMS-Relais** als `switch`, **Einstellungen** als `number`
- Sauberes Verhalten am Bus: **ISO Address Claim**, Frames anderer Knoten werden ignoriert, vom BMS
  selbst gesendete Register nicht zusätzlich abgefragt, alle Werte „unbekannt“, wenn das BMS verstummt
- Fast-Packet-Reassemblierung (PGN 126996, 127506, lange VREGs)
- CI: Host-Tests für die gesamte Dekodierung, Voll- und Minimal-Build, wöchentlich gegen das neueste
  ESPHome-Release

Benötigt ESPHome **2026.7** oder neuer und die Plattform `esp32_can` (TWAI).

---

## Getestet: Lynx Smart BMS 500

Stand 13.12.2026, Lynx Smart BMS 500 (nicht NG) mit einer 12-V-Batterie (200 Ah), ESP32-S3,
ESPHome 2026.11.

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
| VREG `0x2100` | BMS-Flags, Bit 25/26 Laden/Entladen erlaubt ¹ | ✅ |
| VREG `0x0300`–`0x0302` | tiefste/letzte/mittlere Entladung | ✅ (negativ = entnommen) |
| VREG `0x0303`, `0x0304`, `0x0309` | Ladezyklen, Vollentladungen, Synchronisationen | ✅ |
| VREG `0x0305`–`0x0307` | entnommene Ah, min./max. Spannung | ✅ |
| VREG `0x0308` | Sekunden seit Vollladung | ✅ sendet das BMS **von selbst** ca. 1×/s |
| VREG `0x0310` / `0x0311` | entladene / geladene Energie | ✅ |
| VREG `0x030A` / `0x030B` | Anzahl Unter-/Überspannungsalarme | ❌ nicht unterstützt |
| VREG `0x0385` | Min/Max-Zellspannung | ❌ keine Antwort |
| VREG `0x034E` / `0x034F` | Relais | ⚠️ Lesen ✅, Schalten noch nicht getestet |
| VREG `0x1000`–`0x1009` | Batterie-Einstellungen (`number`) | ⚠️ nicht getestet |

¹ Bitlage aus einem Kommentar eines Victron-Entwicklers in
[victronenergy/venus#357](https://github.com/victronenergy/venus/issues/357), nicht in der öffentlichen Doku.

Einzelzellspannungen liefert der (nicht-NG) Lynx Smart BMS über VE.Can **nicht** — die
Lithium-Smart-Batterien melden ihm nur Freigabe- und Alarmsignale. Zellspannungen gibt es nur per
Bluetooth direkt von der Batterie.

**Tipp:** Vom BMS selbst gesendete Werte kommen etwa jede Sekunde. In der eigenen Config drosseln,
z. B. `filters: [or: [delta: 0.1, throttle: 60s]]` für den SoC und `throttle: 60s` für die Sekunden
seit Vollladung.

---

## Hardware

```
Lynx Smart BMS 500                SN65HVD230 (3,3-V-CAN-Transceiver)
  VE.Can-Port (RJ45)
  Pin 1 — CAN H  ──────────────── CANH
  Pin 2 — CAN L  ──────────────── CANL
  Pin 3 — GND    ──────────────── GND
                                  VCC ── 3,3 V
                                  TXD ── ESP32 GPIO5
                                  RXD ── ESP32 GPIO4
```

| RJ45-Pin | Funktion |
|---|---|
| 1 | CAN H |
| 2 | CAN L |
| 3 | GND |
| 8 | +12 V (nicht verwenden) |

- Jeder ESP32 mit TWAI-Controller
- **SN65HVD230** oder ähnlicher 3,3-V-Transceiver (kein Pegelwandler nötig)
- 120-Ω-Abschluss, wenn der ESP32 am Busende sitzt
- VE.Can läuft immer mit **250 kbit/s**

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
    can_id: 0x1               # Pflichtfeld von esp32_can; die Komponente nutzt eigene IDs
    use_extended_id: true
    bit_rate: 250kbps

victron_vecan:
  canbus_id: vecan_bus

  voltage:
    name: "Batteriespannung"
  current:
    name: "Batteriestrom"
  temperature:
    name: "Batterietemperatur"
  state_of_charge:            # PGN 127506, 1 %
    name: "Batterie SoC"
  time_to_go:
    name: "Restlaufzeit"
  contactor:
    name: "BMS Schütz"
  alarm:
    name: "BMS Alarm"
  low_voltage_alarm:
    name: "Unterspannungsalarm"
  high_voltage_alarm:
    name: "Überspannungsalarm"
  allow_charge:               # VREG 0x2100 Bit 25
    name: "Laden erlaubt"
  allow_discharge:            # VREG 0x2100 Bit 26
    name: "Entladen erlaubt"
  product_name:
    name: "BMS Gerätename"
```

Vollständiges Beispiel: [`example.yaml`](example.yaml)

### Hub-Optionen

| Option | Standard | Beschreibung |
|---|---|---|
| `canbus_id` | — | ID der `canbus`-Komponente (Pflicht) |
| `vreg_poll_interval` | `10s` | Pro Intervall wird jedes konfigurierte VREG einmal abgefragt (50 ms Abstand) |
| `bms_timeout` | `30s` | Ohne Frames vom BMS so lange → alle Werte „unbekannt“ (`0s` = aus) |
| `address` | `0x40` | Eigene CAN-Adresse, per ISO Address Claim beansprucht, bei Konflikt automatisch gewechselt |
| `bms_address` | auto | BMS-Adresse fest vorgeben statt automatisch erkennen (mehrere Batterien/Shunts am Bus) |

**Veraltete Hub-Schlüssel:** `state_of_charge_vreg`, `time_to_go_vreg`, `min_cell_voltage`,
`max_cell_voltage`, `cumulative_ah_drawn` und `history_min_voltage` funktionieren weiter, erzeugen beim
Build aber eine Warnung. Stattdessen die Sensor-Plattform nutzen (`type: state_of_charge`, `time_to_go`,
`min_cell_voltage`, `max_cell_voltage`, `cumulative_ah_drawn`, `min_voltage`).

### Weitere VREGs als Sensoren

```yaml
sensor:
  - platform: victron_vecan
    type: charge_cycles          # Vorlage: Register, Typ, Faktor, Einheit vorbelegt
    name: "Ladezyklen"
  - platform: victron_vecan
    type: state_of_charge        # VREG 0x0FFF, 0,01 %
    name: "Batterie SoC (genau)"
    filters:
      - or: [delta: 0.1, throttle: 60s]
  - platform: victron_vecan
    register: 0xEC47             # beliebiges VREG
    data_type: un16              # un8 | un16 | sn16 | un32 | sn32
    multiplier: 1.0
    value_offset: 0              # Byte-Position in mehrteiligen Registern
    name: "Grund Ladesperre"

text_sensor:
  - platform: victron_vecan      # Gerätezustand (0x0201) als Text: "Bulk", "Float", "Fault", ...
    name: "BMS Zustand"
```

| `type` | Register | Wert |
|---|---|---|
| `state_of_charge` | `0x0FFF` | SoC, 0,01 % |
| `time_to_go` | `0x0FFE` | Restlaufzeit, min |
| `min_cell_voltage` / `max_cell_voltage` | `0x0385` (Offset 0 / 2) | Zellspannung, V (vom Lynx Smart BMS nicht beantwortet) |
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
| `charge_voltage_limit` / `discharge_voltage_limit` | `0x0390` / `0x0392` | DVCC-Spannungsgrenzen des BMS, V ¹ |
| `charge_current_limit` / `discharge_current_limit` | `0x0391` / `0x0393` | DVCC-Stromgrenzen des BMS, A ¹ |

¹ Nicht im öffentlichen Dokument; ein Lynx Smart BMS sendet sie etwa alle 5 s von sich aus, geprüft
gegen das, was ein GX an einen Multiplus weitergibt (siehe [docs/VREG.md](docs/VREG.md#dvcc-limits)).
Nutzbar als Eingänge für DVCC ohne GX, z. B. die Option `dvcc` von esphome-vebus.

Register und Einheiten stammen aus Victrons Dokument *VE.Can registers*. Abgefragt werden nur
Register mit konfiguriertem Sensor. Lehnt das Gerät ein Register ab (NACK `0x80xx`), fällt es mit einer
Warnung im Log aus der Abfrage. Werte mit dem „nicht verfügbar“-Marker des Typs werden nicht veröffentlicht.

### BMS-Relais als Schalter

```yaml
switch:
  - platform: victron_vecan
    name: "BMS Relais"
    force_remote_mode: true      # Standard
```

- Schaltet das programmierbare Relais über VREG `0x034E` (0 = offen, 1 = geschlossen).
- `0x034E` wirkt nur im Relais-Modus „Remote“ (`0x034F` = 2). Mit `force_remote_mode: true` stellt die
  Komponente den Modus vor dem Schließen auf 2. **Die bisherige Funktion des Relais (z. B. Alarm) ist
  dann aus.**
- Angezeigt wird der Zustand, **den das BMS meldet**, nicht der Wunschwert. Lehnt das BMS ab oder ist
  es offline, springt der Schalter zurück.
- `restore_mode` ist standardmäßig `DISABLED`: Beim Booten wird das Relais nie geschaltet.

### Einstellungen schreiben (number)

```yaml
number:
  - platform: victron_vecan
    type: capacity               # Vorlage
    name: "Batteriekapazität"
  - platform: victron_vecan      # freies Register
    register: 0x0350
    data_type: sn16
    multiplier: 0.01
    min_value: 0
    max_value: 70
    step: 0.01
    name: "Unterspannungsrelais setzen"
```

- Angezeigt wird immer der Wert, den das BMS zurückmeldet (nach dem Schreiben und in jeder Abfrage-Runde).
  Lehnt das BMS ab, springt die Anzeige zurück und das Log nennt den Fehlercode.
- Vorlagen (aus „Battery settings“ der VE.Can-Doku): `state_of_charge`, `capacity`, `charged_voltage`,
  `charged_current`, `charged_detection_time`, `charge_efficiency`, `peukert_coefficient`,
  `current_threshold`, `average_time_to_go`, `low_soc`, `low_soc_clear`.
- `min_value`/`max_value` der Vorlagen sind UI-Grenzen (aus der Doku, wo sie welche nennt, sonst
  großzügig) und lassen sich überschreiben. Ob der Lynx Smart BMS diese Werte annimmt, ist ungetestet.
- `entity_category` ist `config`.

---

## Verhalten am Bus

- **Address Claim:** Vor dem ersten eigenen Frame beansprucht die Komponente ihre Adresse (PGN 60928)
  mit einer ISO-NAME: Hersteller-Code 2046 (nicht vergeben), Industry Group 4 (Marine), Device Class
  120 / Function 130 (Display) wie Victrons GX-Schnittstelle, Identity aus der MAC. Gewinnt ein anderes
  Gerät den Konflikt, wechselt sie auf die nächste freie Adresse. Auf ISO-Requests nach PGN 60928 antwortet sie.
- **Nur BMS-Frames:** Batterie-PGNs und VREGs anderer Knoten (zweite Batterie, Shunt, MPPT) werden
  ignoriert. Bei mehreren Batterien `bms_address` setzen und pro Batterie einen eigenen
  `victron_vecan`-Block mit eigener `address` anlegen.
- **Abfrage:** Einmal pro `vreg_poll_interval` wird jedes konfigurierte VREG angefragt (50 ms Abstand).
  Register, die das BMS im letzten halben Intervall von selbst gesendet hat, werden übersprungen.
- **Gerätename:** per ISO-Request (PGN 59904) nach PGN 126996 alle 30 s und per VREG `0x010B`
  (Model Name, Fast Packet), bis einer antwortet.
- **BMS-Timeout:** Ohne Frames für `bms_timeout` werden alle Werte „unbekannt“, die BMS-Adresse wird
  vergessen und nach der Rückkehr alles neu angefragt.

Protokoll-Details, Frame-Formate und alle Register: **[docs/VREG.md](docs/VREG.md)**.

### Verwendete PGN-Layouts

| PGN | Bytes (Feldreihenfolge laut canboat) |
|---|---|
| 127508 Battery Status | 0 Instance · 1–2 Spannung 0,01 V · 3–4 Strom 0,1 A signed · 5–6 Temperatur 0,01 K · 7 SID |
| 127506 DC Detailed Status (Fast Packet, 11 Byte) | 0 SID · 1 Instance · 2 DC-Typ · 3 SoC 1 % · 4 SoH 1 % · 5–6 Restlaufzeit 1 min · 7–8 Ripple 0,001 V · 9–10 Restkapazität Ah |
| 127501 Switch Bank Status | 0 Instance · 1 je 2 Bit: Schütz, Alarm, Unterspannung, Überspannung |
| 126996 Product Information (Fast Packet, 134 Byte) | 4–35 Model ID · 36–67 Software-Version · 100–131 Seriennummer |

---

## Tests

```bash
g++ -std=c++17 -Wall -Wextra -Werror -I components/victron_vecan tests/test_codec.cpp -o test_codec && ./test_codec
```

Prüft die gesamte Dekodierung ohne ESPHome: CAN-IDs, VREG-Typen und -Frames, ISO-Request/NAME,
PGN 127508/127506/127501, NMEA-Strings, Fast-Packet-Reassemblierung (inkl. verlorener Frames) und den
Empfangs-Tracker. Die CI baut zusätzlich [`test/test-esp32.yaml`](test/test-esp32.yaml) (alle Optionen und
Plattformen) und [`test/test-esp32-minimal.yaml`](test/test-esp32-minimal.yaml) (nur der Hub).

---

## Ausblick

- [x] BMS-Relais als Schalter, generische VREG-Sensoren, Gerätezustand als Text, Einstellungen als number
- [x] Fast-Packet-VREGs, Gerätename per ISO-Request und VREG `0x010B`
- [x] ISO Address Claim, feste BMS-Adresse für mehrere Batterien
- [x] CI: Host-Tests, Voll- und Minimal-Build, wöchentlich, Frühwarnung gegen ESPHome-dev
- [ ] Bedeutung der BMS-Fehler-/Zustands-/Warncodes (`0x2101`/`0x2102`/`0x2107`) — nicht öffentlich dokumentiert
- [ ] Weitere Geräte (Lynx Shunt VE.Can, SmartSolar MPPT CAN) — braucht Hardware zum Testen

Erfahrungen mit anderen Victron-Geräten sind willkommen — bitte als Issue mit Gerät, Firmware und den
funktionierenden Werten.

---

## Quellen

- [Victron VE.Can registers (öffentliches PDF)](https://www.victronenergy.com/upload/documents/VE.Can-registers-public.pdf)
- [Lynx Smart BMS Handbuch](https://www.victronenergy.com/upload/documents/Lynx_Smart_BMS/109358-Lynx_Smart_BMS-pdf-en.pdf)
- [canboat PGN-Referenz](https://canboat.github.io/canboat/canboat.html)
- [ESPHome CAN-Bus-Komponente](https://esphome.io/components/canbus/)
- [izak/arduino-victron-canbus](https://github.com/izak/arduino-victron-canbus) — Referenz-Implementierung
- [Victron Whitepaper Datenkommunikation (PDF)](https://www.victronenergy.com/upload/documents/Technical-Information-Data-communication-with-Victron-Energy-products_EN.pdf)

## Lizenz

[MIT](LICENSE) — ohne Gewähr, „wie besehen“.
