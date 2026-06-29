# VE.CAN VREG Protokoll

VREG (Victron Registers) sind proprietäre Victron-Register für Parameter, die nicht in Standard-NMEA2000-PGNs abgebildet werden können. Sie laufen über **PGN 0xEF00 (61184)** als Punkt-zu-Punkt- oder Broadcast-Kommunikation.

---

## Frame-Format

Alle Mehrbyte-Werte sind **Little-Endian**.

### Request (8 Byte)

| Byte | Wert | Bedeutung |
|------|------|-----------|
| 0    | `0x66` | Victron Manufacturer Code (Low) |
| 1    | `0x99` | Victron Manufacturer Code (High) |
| 2    | `0x01` | Command: Read Request |
| 3    | `0x00` | Reserved |
| 4    | `vreg & 0xFF` | Register-ID Low Byte |
| 5    | `vreg >> 8` | Register-ID High Byte |
| 6    | `0xFF` | Padding |
| 7    | `0xFF` | Padding |

### Response (8 Byte)

| Byte | Wert | Bedeutung |
|------|------|-----------|
| 0    | `0x66` | Manufacturer Code Low |
| 1    | `0x99` | Manufacturer Code High |
| 2    | `vreg & 0xFF` | Register-ID Low (Echo) |
| 3    | `vreg >> 8`   | Register-ID High (Echo) |
| 4–7  | Datenwert     | 32-Bit Little-Endian |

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

Bekannte Register aus Community-Reverse-Engineering:

| Register | Hex    | Typ | Beschreibung |
|----------|--------|-----|--------------|
| Min cell voltage | `0x0305` | un16 | Minimale Zellspannung (0,01 V) |
| Max cell voltage | `0x0306` | un16 | Maximale Zellspannung (0,01 V) |
| Allowed to charge | `0x2027` | un8 | 1 = Laden erlaubt |
| Allowed to discharge | `0x2028` | un8 | 1 = Entladen erlaubt |

> **Hinweis:** Diese Register-IDs sind nicht offiziell bestätigt. Verifizierung am eigenen Gerät erforderlich.

---

## Polling-Strategie

Die Komponente fragt Register periodisch ab:

```
Interval: 10 Sekunden (konfigurierbar)

Zyklus:
  1. Broadcast-Request an 0xFF (alle Geräte)
  2. Warten auf Response (Timeout: 500 ms)
  3. Response auswerten, nächsten Request senden
```

Da VE.CAN ein geteiltes Medium ist, sendet die Komponente immer nur **einen Request gleichzeitig** und wartet auf die Antwort bevor der nächste Request gesendet wird.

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

Request und Response unterscheiden sich an Byte 2:
- **Request:** Byte 2 = `0x01`
- **Response:** Byte 2 = VREG Low-Byte (≠ `0x01` für die meisten Register)

---

## Quellen

- [VE.Can Registers (public PDF)](https://www.victronenergy.com/upload/documents/VE.Can-registers-public.pdf)
- [izak/arduino-victron-canbus](https://github.com/izak/arduino-victron-canbus) — Referenz-Implementierung
- [Victron Data Communication (PDF)](https://www.victronenergy.com/upload/documents/Technical-Information-Data-communication-with-Victron-Energy-products_EN.pdf)
- [Victron Community: CAN bus protocol specs](https://community.victronenergy.com/questions/13095/victron-can-bus-protocol-specs.html)
