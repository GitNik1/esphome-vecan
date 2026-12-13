# VE.CAN VREG Protokoll

VREG (Victron Registers) sind proprietäre Victron-Register für Parameter, die nicht in Standard-NMEA2000-PGNs abgebildet werden können. Sie laufen über **PGN 0xEF00 (61184)** als Punkt-zu-Punkt- oder Broadcast-Kommunikation.

---

## Frame-Format

Alle Mehrbyte-Werte sind **Little-Endian**.

Laut *VE.Can-registers-public.pdf* haben alle VREG-Frames dasselbe Format:
`0x66 0x99 regId.L regId.H data data data data`. Anfragen und Ablehnungen sind
selbst VREGs: `0x0001` = Victron Request, `0x0002` = Ack/NACK.

### Request (8 Byte)

| Byte | Wert | Bedeutung |
|------|------|-----------|
| 0    | `0x66` | Victron Manufacturer Code (Low) |
| 1    | `0x99` | Victron Manufacturer Code (High) |
| 2–3  | `0x01 0x00` | regId `0x0001` = Victron Request |
| 4    | `vreg & 0xFF` | angefragtes Register, Low Byte |
| 5    | `vreg >> 8` | angefragtes Register, High Byte |
| 6    | `0xFF` | Padding |
| 7    | `0xFF` | Padding |

### Response (8 Byte, wird broadcastet)

| Byte | Wert | Bedeutung |
|------|------|-----------|
| 0    | `0x66` | Manufacturer Code Low |
| 1    | `0x99` | Manufacturer Code High |
| 2    | `vreg & 0xFF` | Register-ID Low |
| 3    | `vreg >> 8`   | Register-ID High |
| 4–7  | Datenwert     | Little-Endian, Länge/Typ je nach Register (un16 nutzt nur Byte 4–5) |

### Lange Werte (Fast Packet)

Register mit mehr als 4 Datenbytes (z. B. `0x010B` Model Name, string32) kommen als
NMEA2000-Fast-Packet über **PGN 0x1EF00 (126720)** bzw. 0x1EFFF als Broadcast — gleiches
Format `0x66 0x99 regL regH data…`, nur länger (max. 219 Byte). Die Komponente setzt sie
zusammen und reicht sie wie normale VREG-Antworten weiter.

### NACK (Register nicht unterstützt)

`0x66 0x99 0x02 0x00 regL regH 0x00 0x80` — regId `0x0002`, Byte 4–5 = angefragtes
Register, Byte 6–7 = Fehlercode (`0x8000` = nicht unterstützt). Die Komponente nimmt
ein so abgelehntes Register aus der Abfrageliste und loggt eine Warnung.

---

## CAN-ID Berechnung

VE.CAN nutzt **29-Bit Extended CAN-IDs** (J1939-Schema).

```
Request an ein Gerät:  0x1CEF0000 | (dest_addr << 8) | src_addr
Request Broadcast:     0x1CEFFF00 | src_addr
Response vom Gerät:    0x1CEF<dst><src>
```

Empfangs-Filter für alle VREG-Responses:
- **Mask:**    `0x1FFFFF00`
- **Pattern:** `0x1CEFFF00`

> Die eigene CAN-Adresse (`src_addr`) muss eindeutig im Bus sein. Standardmäßig wird `0x40` verwendet. Eine vollständige Adressaushandlung nach J1939 (PGN 60928) ist optional.

---

## Bekannte Register-IDs

### Gerätunabhängige Register (Seiten 0x00–0x7F)

| Register | Hex    | Typ   | Einheit | Beschreibung |
|----------|--------|-------|---------|--------------|
| Device State | `0x0201` | un8 | — | Gerätezustand |
| Time to Go | `0x0FFE` | un16 | min | Verbleibende Laufzeit |
| State of Charge | `0x0FFF` | un16 | 0,01 % | Ladezustand (0–10000 = 0–100%) |
| Battery Capacity | `0x1000` | un16 | Ah | Nennkapazität |
| Charged Voltage | `0x1001` | un16 | 0,1 V | Ladeschlussspannung |

### Batterie: Zellspannung und Historie (öffentliche Doku)

| Register | Hex | Typ | Einheit | Beschreibung |
|----------|-----|-----|---------|--------------|
| Cumulative Ah drawn | `0x0305` | sn32 | 0,1 Ah | Insgesamt entnommene Amperestunden (Historie) |
| Minimum main voltage | `0x0306` | sn32 | 0,01 V | Niedrigste je gemessene Batteriespannung (Historie) |
| Maximum main voltage | `0x0307` | sn32 | 0,01 V | Höchste je gemessene Batteriespannung (Historie) |
| Cell voltage | `0x0381` | un8+un8+un16 | 0,01 V | Einzelzelle (Batterie, Zelle, Spannung) — laut Doku nur Lynx Ion |
| Cell voltage min/max (non-volatile) | `0x0384` | un16+un16 | 0,01 V | Historisches Min/Max, `0xFFFF` = n/a |
| Battery min/max cell voltage | `0x0385` | un32 | 0,01 V | Aktuelles Min/Max (`VE_REG_BATTERY_MIN_MAX_CELL_VOLTAGE`) |
| Battery min/max cell temperature | `0x0386` | un32 | — | Aktuelle Min/Max-Zelltemperatur |

`0x0385` steht nur in der Registerliste (`reg-info.pdf`) ohne Byte-Belegung; die
Komponente nimmt dieselbe Belegung wie bei `0x0384` an (Byte 4–5 = Min, Byte 6–7 = Max).
Am Lynx Smart BMS kam im Test auf `0x0385` keine Antwort (während `0x0305`/`0x0306`/`0x2100`
sofort antworteten) — er liefert die Zellspannungen offenbar nicht über VE.Can. Lehnt ein Gerät
das Register per NACK ab, wird es nicht mehr abgefragt.

> **Korrektur:** Frühere Versionen dieser Komponente lasen `0x0305`/`0x0306` als
> Min/Max-Zellspannung. Das sind laut offizieller Doku die Historienwerte oben
> (am Gerät beobachtet: „49,5 V“ = 495 Ah entnommen, „6,19 V“ = Spannungs-Minimum).

### MPPT-spezifische Register (aus `izak/arduino-victron-canbus`)

| Register | Hex    | Beschreibung |
|----------|--------|--------------|
| Yield today | `0xEDD3` | Ertrag heute (Wh) |
| Max power today | `0xEDD2` | Maximale Leistung heute (W) |
| Yield yesterday | `0xEDD1` | Ertrag gestern (Wh) |
| Max power yesterday | `0xEDD0` | Maximale Leistung gestern (W) |
| Input voltage | `0xEDBB` | Panel-Spannung (0,01 V) |
| Input power | `0xEDBC` | Panel-Leistung (W) |
| Charger temperature | `0xEDDB` | Lader-Temperatur (0,01 K) |
| Total yield | `0xEDDC` | Gesamtertrag (0,01 kWh) |
| Error code | `0xEDEC` | Fehlercode |

### Lynx Smart BMS — gerätespezifische Register

Die gerätespezifischen Register (Seiten 0x80–0xEE) sind von Victron **nicht öffentlich dokumentiert**.  
Sie müssen per CAN-Sniffer am realen Gerät ermittelt werden (siehe [Reverse Engineering](#reverse-engineering)).

BMS-Register aus der Registerliste (`reg-info.pdf`), Byte-Belegung nicht öffentlich:

| Register | Hex    | Typ | Beschreibung |
|----------|--------|-----|--------------|
| BMS flags | `0x2100` | un32 | Bitfeld; Bit 25 = Laden erlaubt, Bit 26 = Entladen erlaubt |
| BMS error | `0x2101` | un8 | Fehlercode |
| BMS state | `0x2102` | un8 | Zustand |
| BMS warnings/alarms | `0x2107` | un32 | Bitfeld |
| Allow-charge off reason | `0xEC47` | un16 | Grund für gesperrtes Laden |
| Allow-discharge off reason | `0xEC46` | un16 | Grund für gesperrtes Entladen |
| Relay control | `0x034E` | un8 | 0 = offen, 1 = geschlossen (nur bei Relay mode 2) |
| Relay mode | `0x034F` | un8 | 0 Alarm, 1 Charger, 2 Remote, 3 immer offen, … |

Die Bitlagen von `0x2100` stammen aus einem Kommentar eines Victron-Entwicklers in
[victronenergy/venus#357](https://github.com/victronenergy/venus/issues/357) (2018) und
sind am Lynx Smart BMS noch nicht bestätigt. Die Komponente loggt den Rohwert auf
Level DEBUG (`BMS flags: 0x…`).

> **Korrektur:** Frühere Versionen fragten `0x2027`/`0x2028` ab. `0x2027` ist laut
> Registerliste `VE_REG_LINK_TOTAL_DC_INPUT_POWER`, `0x2028` ist nicht gelistet —
> die Sensoren bekamen am Gerät nie einen Wert.

---

## Polling-Strategie

Die Komponente fragt Register periodisch ab:

```
vreg_poll_interval: 10s (konfigurierbar)

Pro Intervall ein Zyklus:
  - jedes konfigurierte Register wird genau einmal angefragt
  - zwischen zwei Requests liegen mindestens 50 ms
  - Ziel: die BMS-Adresse, sobald bekannt, sonst Broadcast (0xFF)
```

Register, die das Gerät innerhalb des halben Intervalls von selbst gesendet hat
(Victron-Geräte senden viele VREGs „on change“, der Lynx Smart BMS z. B. SoC und
Sekunden seit Vollladung etwa jede Sekunde), werden in der Runde übersprungen.
Das halbe Intervall als Grenze sorgt dafür, dass nur abgefragte Register weiterhin
in jeder Runde angefragt werden.

Jeder Wert wird damit einmal pro Intervall aktualisiert (bei 7 Registern dauert ein
Zyklus ~350 ms). Auf Antworten wird nicht gewartet: Victron-Geräte beantworten jeden
Request (Wert als Broadcast oder NACK), die Antworten werden asynchron ausgewertet.
Nur Register mit konfiguriertem Sensor werden abgefragt; per NACK `0x8000` abgelehnte
Register fallen aus der Liste.

## BMS-Ausfall

Jeder Broadcast-PGN des BMS (127508, 127506, 127501) zählt als Lebenszeichen. Kommt
für `bms_timeout` (Standard 30 s, `0s` = aus) nichts, setzt die Komponente alle Sensoren
auf „unbekannt“, vergisst die BMS-Adresse und loggt eine Warnung. Sobald wieder Frames
kommen, laufen die Werte normal weiter.

---

## Reverse Engineering

Um gerätespezifische Register-IDs des Lynx Smart BMS zu ermitteln:

### 1. Candump auf Venus OS / GX-Gerät

```bash
# Auf dem Cerbo GX / Venus OS einloggen
ssh root@venus.local

# CAN-Interface aktivieren und sniffen
candump -ta -x can0 | grep "1CEF"
```

Das GX-Gerät fragt den BMS laufend über VREGs ab. Die aufgezeichneten Frame-IDs und Payloads zeigen die tatsächlich verwendeten Register.

### 2. ESPHome Raw-Logger

Mit der `canbus`-Komponente alle Frames loggen:

```yaml
canbus:
  - platform: esp32_can
    id: vecan_bus
    tx_pin: GPIO5
    rx_pin: GPIO4
    bit_rate: 250kbps
    on_frame:
      - can_id: 0x1CEF0000
        can_id_mask: 0x1FFF0000
        use_extended_id: true
        then:
          - lambda: |-
              if (x.size() >= 6 && x[0] == 0x66 && x[1] == 0x99) {
                uint16_t vreg = x[2] | ((uint16_t)x[3] << 8);
                ESP_LOGI("vreg_sniffer", "VREG 0x%04X from CAN-ID 0x%08X", vreg, can_id);
              }
```

### 3. Frame-Analyse

Request und Response unterscheiden sich an Byte 2–3 (regId):
- **Request:** regId = `0x0001`, angefragtes Register in Byte 4–5
- **NACK:** regId = `0x0002`
- **Response:** regId = das Register selbst

Nur Byte 2 zu prüfen reicht nicht: Register mit Low-Byte `0x01` (z. B. `0x0201`) würden sonst als Request verworfen.

---

## Quellen

- [VE.Can Registers (public PDF)](https://www.victronenergy.com/upload/documents/VE.Can-registers-public.pdf)
- [Registerliste reg-info.pdf (Victron Community)](https://communityarchive.victronenergy.com/storage/attachments/reg-info.pdf)
- [izak/arduino-victron-canbus](https://github.com/izak/arduino-victron-canbus) — Referenz-Implementierung
- [Victron Data Communication (PDF)](https://www.victronenergy.com/upload/documents/Technical-Information-Data-communication-with-Victron-Energy-products_EN.pdf)
- [Victron Community: CAN bus protocol specs](https://community.victronenergy.com/questions/13095/victron-can-bus-protocol-specs.html)
