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
- **BMS-Relais** und Ein/Aus-Einstellungen als `switch`, **Einstellungen** (Batteriemonitor, Alarme,
  Relais) als `number`, Relais-Modus als `select`, **Befehle** (Synchronisieren, Historie löschen, …)
  als `button`
- Dokumentierte **BMS-Bitfelder** als `binary_sensor`, Firmware-Version, Seriennummer und Produkt-ID
  als `text_sensor`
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
| VREG `0x0385` | Min/Max-Zellspannung | ❌ NACK `0x8001` (nicht unterstützt) |
| VREG `0x034E` / `0x034F` | Relaissteuerung / Relais-Modus | ❌ nicht unterstützt: beide NACK `0x8001` auf Einzelanfragen der Komponente (16.12.2026); der Lynx hat seine Relais-Einstellungen woanders (Relais-Modus = `0x2104`, Alarmrelais-Modus = `0x2103` Bit 1) |
| VREG `0x1000` | Batteriekapazität (`number`) | ✅ Schreiben angenommen (200 Ah mit gleichem Wert neu geschrieben, 15.12.2026) |
| VREG `0x1001`–`0x1003` | Spannung geladen, Schweifstrom, Zeiterkennung Vollladung (`number`) | ✅ von camper-c1 geschrieben und zurückgestellt (13,9→13,8→13,9 V, 4,0→4,1→4,0 %, 3→4→3 min, 16.12.2026) |
| VREG `0x1008` / `0x1009` | Lynx: Entladeboden / Niedrige SoC-Warnstufe (`number` `low_soc` / `low_soc_clear`) | ✅ Zuordnung mit VictronConnect bestätigt, von camper-c1 geschrieben (10→11→10 %) |
| VREG `0x1004`–`0x1007` | weitere Batteriemonitor-Einstellungen (`number`) | ⚠️ nicht getestet; `0x1004`/`0x1005` beantwortet der Lynx nicht |
| VREG `0x2103` Bit 0 | Voralarm (`switch`) | ✅ Schreiben angenommen: von camper-c1 ein- und wieder ausgeschaltet, übrige Bits unverändert (16.12.2026) |
| VREG `0x2103` Bits 1, 3, 7 | Lynx-Einstellungen (`switch`) | ✅ jeweils von camper-c1 ein- und wieder ausgeschaltet (16.12.2026) |
| VREG `0x210B`, `0xEDF9`, `0xEDF8`, `0x0387` | SoC-Schwelle, Absorptionszeit, Wiederholintervall, parallele Batterien (`number`) | ✅ von camper-c1 geschrieben und zurückgestellt (70→71→70 %, 2→2,25→2 h, 30→31→30 Tage, 1→2→1) |
| VREG `0x2161` (Sicherungsname, `text`) | Lynx-Sicherungsname als Fast Packet | ✅ „Orion XS“ → „Orion XS2“ → „Orion XS“ von camper-c1 geschrieben und zurückgelesen (16.12.2026); Einzel-Frame-Namen mit 2, 3 und 4 Zeichen geschrieben und zurückgelesen (20.12.2026); auch mit 1 Zeichen (vorher verwarf die Komponente VREG-Antworten unter 6 Bytes) |
| VREG `0x2104` (`select` `lynx_relay_mode`) | Lynx-Relais-Modus | ✅ Lesen; Schreiben mit dem aktuellen Wert (Alarmrelais) angenommen; andere Modi nur aus VictronConnect gesetzt |
| VREG `0x0090` (`switch` `bluetooth`) | Lynx-Bluetooth an/aus | ✅ von camper-c1 aus- und wieder eingeschaltet, jeweils zurückgelesen (18.12.2026) |
| VREG `0x0200` | Gerätemodus (nur `text_sensor`) | ⚠️ absichtlich nur lesend: „Aus“ öffnet das Schütz und trennt die Batterie, deshalb gibt es keine Schalter-Vorlage |
| VREG `0x010E` | Identify (`switch`) | ❌ Lesen OK, Schreiben mit `0x8102` abgelehnt |
| VREG `0x0100` / `0x0102` / `0x010A` | Produkt-ID / Firmware / Seriennummer | ✅ `0xA3E5` / `v1.18` / per Fast Packet (15.12.2026) |
| VREG `0x0120` | Uptime | ✅ sendet das BMS **von selbst** ca. alle 2 s |
| VREG `0xED8D` / `0xED8F` | Kanal-Spannung / -Strom | ✅ (0,01 V / 0,1 A) |
| VREG `0x0370`–`0x0372` | dokumentierte BMS-Flags/-Zustand/-Fehler | ❌ NACK `0x8001` (nicht unterstützt) |
| VREG `0x0382` | Mittelpunktspannung | ❌ NACK `0x8001` |
| VREG `0xEDEC` / `0xED8E` | Batterietemperatur / Kanal-Leistung | ❌ kein Wert |
| Gruppenabfrage `0x0300`/`0xFFE0` | gesamte Historie mit einem Frame | ✅ |
| Gruppenabfrage `0x0370`/`0xFFFC` | nur nicht unterstützte Register | ✅ NACK, Rückfall auf Einzelabfragen |
| Gruppenabfrage `0x0380`/`0xFFF8` | `0x0382` + `0x0385` | ⚠️ keine Antwort, nach zwei Runden Rückfall auf Einzelabfragen |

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
  Pin 7 — CAN H  ──────────────── CANH
  Pin 8 — CAN L  ──────────────── CANL
  Pin 3 — GND    ──────────────── GND
                                  VCC ── 3,3 V
                                  TXD ── ESP32 GPIO5
                                  RXD ── ESP32 GPIO4
```

| RJ45-Pin | Funktion |
|---|---|
| 7 | CAN H |
| 8 | CAN L |
| 3 | GND |
| alle anderen | offen lassen und isolieren, sie können Versorgungsspannung führen |

Frühere Fassungen dieser Seite nannten Pin 1 und 2 für CAN H/L, das war falsch. Quelle: Victron,
[VE.Can to CAN-bus BMS cable](https://www.victronenergy.com/live/battery_compatibility:can-bus_bms-cable),
Spalte „Victron VE.Can side“.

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
| `vreg_timeout` | 3 × Abfrageintervall, mind. `60s` | Kommt ein VREG so lange nicht an, obwohl das BMS online ist → Wert „unbekannt“ (`0s` = aus). Für DVCC-Eingänge kleiner wählen, z. B. `20s` |
| `address` | `0x40` | Eigene CAN-Adresse, per ISO Address Claim beansprucht, bei Konflikt automatisch gewechselt |
| `bms_address` | auto | BMS-Adresse fest vorgeben statt automatisch erkennen. **Pflicht für alles, was schreibt** (`switch`, `number`, `select`, `text`, `button`), damit kein anderes Gerät am Bus verstellt wird; ebenso bei mehreren Batterien/Shunts am Bus. Sie steht im Log: `Discovered BMS at CAN address 0x29` |
| `group_requests` | `false` | Benachbarte VREGs mit **einer** Abfrage per Maske holen (experimentell, siehe unten) |
| `dump_frames` | `false` | Jeden empfangenen Frame loggen (Tag `victron_vecan.frame`, Level INFO), VREGs dekodiert — zum Entschlüsseln, z. B. was ein GX beim BMS abfragt |

**Veraltete Hub-Schlüssel:** `state_of_charge_vreg`, `time_to_go_vreg`, `cumulative_ah_drawn` und
`history_min_voltage` funktionieren weiter, erzeugen beim Build aber eine Warnung. Stattdessen die
Sensor-Plattform nutzen (`type: state_of_charge`, `time_to_go`, `cumulative_ah_drawn`, `min_voltage`).
Die Hub-Schlüssel `min_cell_voltage` und `max_cell_voltage` (VREG `0x0385`) sind entfernt: Der Lynx
Smart BMS unterstützt das Register nicht. Andere Geräte lassen sich mit `register: 0x0385, multiplier: 0.01, value_offset: 0` (min) bzw. `2` (max) auslesen.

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
    add: 0                       # nach dem Faktor addiert (-273.15 für 0,01 K -> °C)
    name: "Grund Ladesperre"

text_sensor:
  - platform: victron_vecan      # Gerätezustand (0x0201) als Text: "Bulk", "Float", "Fault", ...
    name: "BMS Zustand"
  - platform: victron_vecan
    type: firmware_version       # device_state | bms_state | device_mode | firmware_version | serial_number | product_id | bms_error | bms_alarms
    name: "BMS Firmware"
  - platform: victron_vecan
    type: error_history          # Lynx: letzte Fehler, index 1 (neuester) ... 4
    index: 1
    name: "BMS Last Error"
  - platform: victron_vecan
    type: fuse_name              # Lynx: Name einer Verteiler-Sicherung, distributor A-D, fuse 1-4
    distributor: A
    fuse: 1
    name: "Fuse A1 Name"

binary_sensor:
  - platform: victron_vecan
    type: allowed_to_charge      # ein Bit eines Bitfelds, Tabelle unten
    name: "Laden erlaubt"
  - platform: victron_vecan
    register: 0x2100             # beliebiges Bit eines beliebigen VREGs
    bit: 7
    name: "BMS-Flag Bit 7"
```

| `type` | Register | Wert |
|---|---|---|
| `state_of_charge` | `0x0FFF` | SoC, 0,01 % |
| `time_to_go` | `0x0FFE` | Restlaufzeit, min |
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
| `low_aux_voltage_alarms` / `high_aux_voltage_alarms` | `0x030C` / `0x030D` | Anzahl Alarme Hilfs-/Starterbatterie |
| `min_aux_voltage` / `max_aux_voltage` | `0x030E` / `0x030F` | niedrigste/höchste Hilfsspannung, V |
| `battery_count` / `cells_per_battery` / `batteries_parallel` / `batteries_series` | `0x0380` (Offset 0–3) | Batteriekonfiguration (laut Doku nur NG-Batterien) |
| `channel_voltage` / `channel_current` | `0xED8D` / `0xED8F` | DC-Kanal 1: V (0,01 V) / A ² |
| `current_offset` | `0x1034` | Stromoffset, ADC-Counts (Diagnose) |
| `uptime` | `0x0120` | Zeit seit Start, s (Diagnose) |
| `device_state` | `0x0201` | Gerätezustand (Code) |
| `consumed_ah` | `0xEEFF` | verbrauchte Ah, negativ = entnommen ³ |
| `bms_alarms` | `0x2107` | veraltet: ein Sensorwert (float) verliert die untersten Bits, stattdessen `text_sensor` `bms_alarms` nutzen ³ |
| `charge_voltage_limit` / `discharge_voltage_limit` | `0x0390` / `0x0392` | DVCC-Spannungsgrenzen des BMS, V ¹ |
| `charge_current_limit` / `discharge_current_limit` | `0x0391` / `0x0393` | DVCC-Stromgrenzen des BMS, A ¹ |

¹ Nicht im öffentlichen Dokument; ein Lynx Smart BMS sendet sie etwa alle 5 s von sich aus, geprüft
gegen das, was ein GX an einen Multiplus weitergibt (siehe [docs/VREG.md](docs/VREG.md#dvcc-limits)).
Nutzbar als Eingänge für DVCC ohne GX, z. B. die Option `dvcc` von esphome-vebus: vollständige
Konfigurationen und Anschluss in [esphome-victron-examples](https://github.com/GitNik1/esphome-victron-examples) (Englisch). Dieselben Grenzen
stehen nochmal in `0x2015` (Ladestromgrenze, dokumentiert unter „Dynamic Charger Control“) und den
undokumentierten `0x2001`/`0x2017`.

² Ein Lynx Smart BMS sendet `0xED8D`/`0xED8F` von selbst (Mitschnitt 14.12.2026).

³ Nicht im öffentlichen Dokument; der Lynx Smart BMS sendet sie von selbst, `consumed_ah` stimmt mit
dem GX überein (Mitschnitt 15.12.2026, [docs/VREG.md](docs/VREG.md)).

**Binärsensor-Vorlagen** (`binary_sensor`, `type:`):

| Register | `type` |
|---|---|
| `0x2100` BMS-Flags (Registerliste) | `allowed_to_charge` (Bit 25), `allowed_to_discharge` (Bit 26), `low_soc_warning` (Bit 21, Lynx) |
| `0x2107` Lynx-Alarmfelder | `lynx_any_alarm` (irgendein 2-Bit-Feld = `10`), `lynx_alarm_field_5`, `lynx_alarm_field_6` |
| `0x2152` Lynx-Sicherungszustände, Distributor A | `fuse_a1_in_use` … `fuse_a4_in_use`, `fuse_a1_blown` … `fuse_a4_blown` |

Die Lynx-Vorlagen stammen aus Tests an einem Lynx Smart BMS (docs/VREG.md „Low SoC alarm and status
bit fields“): Eine SoC-Warnstufe über dem SoC setzte `0x2100` Bit 21 und schaltete die `0x2107`-Felder
5 und 6 von `01` (OK) auf `10` (aktiv) — welches davon der Low-SoC-Alarm ist, ist noch offen.
`0x2152` hat 2 Bit pro Sicherung: `10` = im Einsatz, `01` = nicht im Einsatz (geprüft); `11` für
„ausgelöst“ ist eine Annahme, `fuse_aN_blown` also ungeprüft.

Eigene Felder: `width` (Bits, Standard 1), `on_value` (Standard 1) und `any_field` (irgendein Feld
dieser Breite ab `bit` passt), z. B. `register: 0x2107, bit: 0, width: 2, on_value: 2, any_field: true`.

Für die Fehler eines Lynx Smart BMS den `text_sensor` `type: bms_error` (`0x2101`) nutzen; die
dokumentierten Lynx-Ion-Fehlerflags `0x0372` lehnt er ab.

**Textsensor-Typen:** `device_state` (`0x0201`, Standard), `firmware_version` (`0x0102`, z. B. `v3.02`),
`serial_number` (`0x010A`), `product_id` (`0x0100`, Victron-Produkt-ID als Hex), `bms_state`
(`0x2102`: Initializing, Running, Error, Standby, Shutting Down), `device_mode` (`0x0200`: Charger
Only, Inverter Only, On, Off, Eco), `bms_error`
(`0x2101`, Lynx-BMS-Fehler so, wie ein GX ihn anzeigt, z. B. `#0 No error`, `#25 Pre-charge error`).
Firmware, Seriennummer und Produkt-ID werden abgefragt, bis sie ankommen, danach nicht mehr.

`bms_error` nimmt die Texte aus den dokumentierten Lynx-Ion-Fehlerflags (`0x0372`): Ein GX nummeriert
die Fehler des Lynx Smart BMS genauso (#25 Vorladefehler, #26 Schützfehler). Codes ohne bekannten
Text erscheinen als bloße Nummer (`#30`). Am Lynx Smart BMS bisher nur mit Code 0 geprüft.

Zwei weitere Typen für ein Lynx Smart BMS (Register nicht im öffentlichen Dokument, per Registerscan
gefunden, siehe [docs/VREG.md](docs/VREG.md)):

| `type` | Optionen | Register | Beispiel |
|---|---|---|---|
| `error_history` | `index: 1`–`4` (1 = neuester) | Code-Byte n von `0x2110`, Zeit `0x2115`–`0x2118`, Laufzeit `0x0120` | `#25 Pre-charge error, 258 d 17 h ago` |
| `fuse_name` | `distributor: A`–`D`, `fuse: 1`–`4` | `0x2160` + 4 × Verteiler + Sicherung − 1 (String) | `Kleinverteiler` |

Der Lynx speichert den Zeitpunkt eines Fehlers als seine damalige Laufzeit; `error_history` zeigt
deshalb das Alter („… ago“) statt eines Datums und lässt es weg, wenn es keinen Zeitstempel gibt oder
der Lynx seitdem neu gestartet ist. Geprüft an einem Lynx Smart BMS (Firmware v1.18): Fehler #25, #25,
#26, #26, die ersten beiden zu den Zeiten, die VictronConnect anzeigt. `fuse_name` wird wie die
Seriennummer abgefragt, bis der Name ankommt; am Gerät geprüft nur Verteiler A. String-Register
(`fuse_name`, `serial_number`, Modellname) werden immer einzeln abgefragt, auch mit
`group_requests: true`, weil der Lynx auf eine maskierte Anfrage alle Strings des Blocks auf einmal
schickt.

Register und Einheiten stammen aus Victrons Dokument *VE.Can registers*. Abgefragt werden nur
Register mit konfiguriertem Sensor. Lehnt das Gerät ein Register als nicht unterstützt ab (NACK `0x80xx`), fällt es mit einer Warnung im
Log aus der Abfrage; andere NACK-Codes (z. B. ein abgelehnter Schreibbefehl) beenden die Abfrage nicht. Werte
mit dem „nicht verfügbar“-Marker des Typs setzen den Sensor auf „unbekannt“ (z. B. Restlaufzeit beim Laden). Ablehnungen stehen mit ihrer
Bedeutung im Log (z. B. `0x8300 (invalid value / not allowed)`).

### BMS-Relais als Schalter

```yaml
switch:
  - platform: victron_vecan
    name: "BMS Relais"
    force_remote_mode: true      # Standard
```

- Schaltet das programmierbare Relais über VREG `0x034E` (0 = offen, 1 = geschlossen).
- **Nicht für einen Lynx Smart BMS:** Er lehnt `0x034E` und `0x034F` ab (NACK `0x8001`, Test 16.12.2026).
  Dieser Schalter und das `relay_mode`-Select passen nur zu Geräten mit diesen dokumentierten Relais-Registern.
- `0x034E` wirkt nur im Relais-Modus „Remote“ (`0x034F` = 2). Mit `force_remote_mode: true` stellt die
  Komponente den Modus vor dem Schließen auf 2. **Die bisherige Funktion des Relais (z. B. Alarm) ist
  dann aus.**
- Angezeigt wird der Zustand, **den das BMS meldet**, nicht der Wunschwert. Lehnt das BMS ab oder ist
  es offline, springt der Schalter zurück.
- `restore_mode` ist standardmäßig `DISABLED`: Beim Booten wird das Relais nie geschaltet.

Weitere Ein/Aus-Einstellungen per `type:` (Zustand vom BMS zurückgelesen, `restore_mode: DISABLED`):

| `type` | Register | Bedeutung |
|---|---|---|
| `relay` (Standard) | `0x034E` | programmierbares Relais, siehe oben |
| `relay_invert` | `0x034D` | Relais invertieren (nicht in Relais-Modus 2 oder 3) |
| `fuse_blown_alarm` | `0x0330` | Alarm bei ausgelöster Sicherung |
| `fuse_blown_relay` | `0x0360` | ausgelöste Sicherung schaltet das Relais |
| `identify` | `0x010E` | Identifikationsmodus (Gerät blinkt/piept) |
| `bluetooth` | `0x0090` Bit 0 | Bluetooth-Schnittstelle an/aus (BMV-HEX-Protokoll „Bluetooth mode“). Aus sperrt VictronConnect per Bluetooth aus; wieder einschalten über VE.Can |
| `pre_alarm` | `0x2103` Bit 0 | Lynx Smart BMS: Voralarm |
| `alarm_relay_continuous` | `0x2103` Bit 1 | Lynx: Alarmrelais-Modus kontinuierlich (aus = intermittierend) |
| `discharge_limit_on_pre_alarm` | `0x2103` Bit 3 | Lynx: Entladestrombegrenzung bei Voralarm (DVCC) |
| `current_direction_reversed` | `0x2103` Bit 7 | Lynx: Messrichtung umgekehrt (Batterien rechts am BMS) — nur ändern, wenn die Verkabelung es verlangt |

Die `0x2103`-Schalter sind Bits eines Lynx-Einstellungsregisters (nicht im öffentlichen Dokument;
gefunden, indem jede Einstellung in VictronConnect umgestellt und der Schreibbefehl des GX
mitgeschnitten wurde, siehe [docs/VREG.md](docs/VREG.md)). Ein Schalter schreibt das Register per
Lesen-Ändern-Schreiben: Der Hub fragt zuerst den aktuellen Wert ab und schreibt, wenn die Antwort da
ist, immer nur ein Schreibvorgang auf einmal. So überschreiben sich mehrere gleichzeitig geschaltete
Schalter und Änderungen aus VictronConnect nicht gegenseitig. Antwortet das BMS nicht, wird nichts
geschrieben (Warnung im Log). Geprüft: Der GX schreibt genau diese Bits (`0x01`, `0x02`, `0x08`,
`0x80`); Schreiben durch die Komponente ist mit `pre_alarm` geprüft (ein und wieder aus, die
übrigen Bits blieben unverändert).

### Relais-Modus (select)

```yaml
select:
  - platform: victron_vecan
    type: relay_mode             # 0x034F
    name: "BMS Relais-Modus"
  - platform: victron_vecan      # beliebiges un8-Aufzählungsregister, hier mit eigenen Namen
    name: "BMS Relais-Modus (eigene Namen)"
    register: 0x034F
    options:
      0: "Alarm"
      2: "Ferngesteuert"
      3: "Aus"
```

Optionen von `relay_mode`: Alarm, Charger, Remote, Always Open, Inverter Normal Operation, Battery
Low, Fan Active, Indicator. Eigene Optionen nutzen die Werte 0–254 (`0xFF` heißt „nicht verfügbar“).
Angezeigt wird die Option, die das BMS zurückmeldet. `write_length` (1, 2 oder 4, Standard 1) legt
fest, wie viele Bytes ein Schreibbefehl sendet.

**Lynx Smart BMS:** `type: lynx_relay_mode` nutzen (`0x2104`, wie beim GX mit 4 Bytes geschrieben):
Alarmrelais (0), Lichtmaschine ATC (1), Anzeigelampe (2). Gefunden durch Umstellen in VictronConnect
(0 und 2 mitgeschnitten; 1 folgt aus der Reihenfolge und wurde nicht gesetzt, weil das Relais in
diesem Modus schließt, solange das Schütz geschlossen ist). Der Lynx lehnt `0x034F` ab, `relay_mode`
funktioniert dort also nicht.

> [!CAUTION]
> Kein `select` für den Gerätemodus (`0x0200`) eines Lynx Smart BMS anlegen: „Aus“ öffnet das Schütz
> und trennt die Batterie von der ganzen Anlage, auch von diesem ESP.

### Sicherungsnamen (text)

```yaml
text:
  - platform: victron_vecan
    distributor: A               # A–D
    fuse: 1                      # 1–4
    name: "Sicherung A1 Name"
```

Beschreibbarer Name einer Lynx-Verteiler-Sicherung (`0x2160` + 4 × Verteiler + Sicherung − 1). Namen
bis 4 Zeichen gehen als ein VREG-Frame raus, längere (bis 32) als an das BMS adressiertes VREG-Fast-
Packet, genau wie beim GX; danach wird der Name vom BMS zurückgelesen. Ein leerer Name heißt in
VictronConnect „Sicherung nicht im Einsatz“. Nur lesend: `text_sensor` `type: fuse_name`.

### Befehle (button)

```yaml
button:
  - platform: victron_vecan
    type: synchronize            # zero_current | synchronize | clear_history | acknowledge_alarm | restore_defaults
    name: "BMS synchronisieren"
```

| `type` | Register | Wirkung |
|---|---|---|
| `zero_current` | `0x1029` | Stromnullpunkt kalibrieren — nur ohne Last und ohne Ladegerät! |
| `synchronize` | `0x102C` | Batteriemonitor synchronisieren (SoC = 100 %) |
| `clear_history` | `0x1030` | alle Historienwerte löschen |
| `acknowledge_alarm` | `0x031F` | aktiven Alarm quittieren (bleibt aktiv, solange die Ursache besteht) |
| `restore_defaults` | `0x0004` | **alle Einstellungen auf Werkszustand** (außer der Netzwerkadresse). Nur mit `allow_factory_reset: true`, sonst wird die Config abgelehnt |

Die Befehle gehen ohne Nutzdaten raus; die Antwort des BMS (ACK oder NACK mit Bedeutung) steht im
Log. Keiner der Befehle ist am Lynx Smart BMS getestet. `entity_category` ist `config`.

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
  - platform: victron_vecan
    type: high_temperature_relay_set   # 0x035C, 0,01 K in °C angezeigt
    name: "Übertemperatur-Relais"
```

- Angezeigt wird immer der Wert, den das BMS zurückmeldet (nach dem Schreiben und in jeder Abfrage-Runde).
  Lehnt das BMS ab, springt die Anzeige zurück und das Log nennt den Fehlercode.
- Vorlagen (aus der VE.Can-Doku):
  - Batteriemonitor (`0x0FFF`, `0x1000`–`0x1009`): `state_of_charge`, `capacity`, `charged_voltage`,
    `charged_current`, `charged_detection_time`, `charge_efficiency`, `peukert_coefficient`,
    `current_threshold`, `average_time_to_go`, `low_soc`, `low_soc_clear`.
  - Alarme (`0x0320`–`0x0329`), jeweils als `<name>_set` / `<name>_clear`: `low_voltage_alarm`,
    `high_voltage_alarm`, `low_aux_voltage_alarm`, `high_aux_voltage_alarm` (V), `low_soc_alarm` (%).
  - Relais (`0x100A`/`0x100B`, `0x0350`–`0x035F`): `relay_minimum_on_time`, `relay_off_delay` (min) und
    als `<name>_set` / `<name>_clear`: `low_voltage_relay`, `high_voltage_relay`,
    `low_aux_voltage_relay`, `high_aux_voltage_relay`, `low_soc_relay`, `low_temperature_relay`,
    `high_temperature_relay`, `high_internal_temperature_relay`.
  - Ein Alarm bzw. eine Relais-Bedingung ist aus, wenn Set- und Clear-Wert beide 0 sind.
  - DVCC-Einstellungen des Lynx Smart BMS (nicht in der Doku, siehe [docs/VREG.md](docs/VREG.md)):
    `absorption_time` (`0xEDF9`, h), `repeated_absorption_interval` (`0xEDF8`, Tage),
    `soc_threshold` (`0x210B`, %, „Schwellenwert des Ladezustands“ in VictronConnect),
    `parallel_batteries` (`0x0387`, Anzahl paralleler Batteriestränge). Die gelesenen Werte stimmen
    mit VictronConnect überein (2 h, 30 Tage, 70 %, 1); Schreiben ist für alle vier von camper-c1
    aus getestet (geändert und zurückgestellt).
  - Am Lynx Smart BMS ist `low_soc` (`0x1008`) der „Entladeboden“ und `low_soc_clear` (`0x1009`) die
    „Niedrige SoC-Warnstufe“ aus VictronConnect (dort durch Umstellen bestätigt).
  - Ein Lynx Smart BMS hat keine der Alarm-/Relais-Schwellen (`0x0320`–`0x0362`) und keine Lade-
    effizienz bzw. Peukert-Einstellung (`0x1004`/`0x1005`): VictronConnect zeigt keine davon, und ein
    Registerscan bekam keine Antwort (nicht einzeln geprüft); diese Vorlagen passen also sehr
    wahrscheinlich nur zu anderen Geräten (z. B. einem Batteriemonitor).
- `add` (Standard 0) wird nach dem Faktor addiert; die Temperatur-Vorlagen nutzen `-273.15`, weil die
  Register 0,01 K speichern.
- `off_value`: Wert, der für den Registerwert 0 (= aus) angezeigt und eingegeben wird. Die
  Temperatur-Vorlagen nutzen dafür ihren `min_value`: `-41` °C heißt „aus“. Nicht am Gerät getestet.
- `min_value`/`max_value` der Vorlagen sind UI-Grenzen (aus der Doku, wo sie welche nennt, sonst
  großzügig) und lassen sich überschreiben. Am Lynx Smart BMS bisher
  geschriebene Vorlagen stehen oben in der Testtabelle, alle übrigen sind ungetestet.
- `entity_category` ist `config`.

---

## Verhalten am Bus

- **Address Claim:** Vor dem ersten eigenen Frame beansprucht die Komponente ihre Adresse (PGN 60928)
  mit einer ISO-NAME: Hersteller-Code 2046 (nicht vergeben), Industry Group 4 (Marine), Device Class
  120 / Function 130 (Display) wie Victrons GX-Schnittstelle, Identity aus der MAC. Gewinnt ein anderes
  Gerät den Konflikt, wechselt sie auf die nächste freie Adresse. Auf ISO-Requests nach PGN 60928 antwortet sie.
- **Anfragen an die Komponente:** Eine VREG-Abfrage oder ein Schreibbefehl an die eigene Adresse
  wird mit NACK `0x8000` (keine VREG-Unterstützung) beantwortet, wie es Victrons Dokument mindestens
  verlangt. Ein GX fragt nach dem Start jeden Knoten nach `0xDF01`.
- **Fast Packets:** Mehrere Fast Packets eines Absenders, die verschachtelt ankommen (verschiedene
  Sequenzkennungen, z. B. ein Lynx, der eine ganze Registerseite beantwortet), werden getrennt
  zusammengesetzt.
- **Eigene Produktinfo:** Auf einen ISO-Request nach PGN 126996 sendet die Komponente ihre
  Produktinfo (Fast Packet): Modell „ESPHome victron_vecan“, Software = ESPHome-Version, Modellversion =
  ESPHome-Gerätename, Seriennummer = MAC. Ein GX zeigt sie dann unter den VE.Can-Geräten mit diesem
  Namen statt „undefined“.
- **Nur BMS-Frames:** Batterie-PGNs und VREGs anderer Knoten (zweite Batterie, Shunt, MPPT) werden
  ignoriert. Bei mehreren Batterien `bms_address` setzen und pro Batterie einen eigenen
  `victron_vecan`-Block mit eigener `address` anlegen (als Liste; die Plattformen brauchen dann
  `victron_vecan_id`):

  ```yaml
  victron_vecan:
    - {id: bms_1, canbus_id: vecan_bus, bms_address: 0x29, address: 0x40}
    - {id: bms_2, canbus_id: vecan_bus, bms_address: 0x2A, address: 0x41}
  ```
- **Abfrage:** Einmal pro `vreg_poll_interval` wird jedes konfigurierte VREG angefragt (50 ms Abstand).
  Register, die das BMS im letzten halben Intervall von selbst gesendet hat, werden übersprungen.
  Dauert eine Runde länger als das Intervall (mehr als etwa 20 Register pro Sekunde), wird sie erst
  beendet (Warnung im Log).
- **Gruppenabfragen** (`group_requests: true`): Liegen mehrere konfigurierte Register in einem
  ausgerichteten Block (z. B. die Historie `0x0300`–`0x0311`), fragt die Komponente den Block mit einer
  Maske ab (`0x0300`/`0xFFE0`) statt jedes Register einzeln. Ein Block wird nur genommen, wenn er zu
  mindestens einem Viertel aus gewünschten Registern besteht. Antwortet das Gerät zweimal nicht auf eine
  Gruppe oder lehnt es sie ab, fällt die Gruppe dauerhaft auf Einzelabfragen zurück (Warnung im Log).
  Fehlt ein Register in der Antwort, wird es in der nächsten Runde zusätzlich einzeln abgefragt. Läuft
  am Lynx Smart BMS 500 (Firmware v1.18, siehe Testtabelle); bleibt standardmäßig aus, bis weitere
  Geräte getestet sind.
- **Statische Werte** (Firmware, Seriennummer, Produkt-ID) werden abgefragt, bis sie ankommen.
- **Gerätename:** per ISO-Request (PGN 59904) nach PGN 126996 alle 30 s und per VREG `0x010B`
  (Model Name, Fast Packet), bis einer antwortet.
- **BMS-Timeout:** Ohne Frames für `bms_timeout` werden alle Werte „unbekannt“, die BMS-Adresse wird
  vergessen und nach der Rückkehr alles neu angefragt.
- **VREG-Timeout:** Auch ein einzelnes Register, das nicht mehr ankommt (`vreg_timeout`), wird
  „unbekannt“. Statische Werte sind ausgenommen; `switch` und `select` kennen kein „unbekannt“ und
  behalten den letzten Zustand.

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
PGN 127508/127506/127501, NMEA-Strings, Fast-Packet-Reassemblierung (inkl. verlorener Frames), den
Empfangs-Tracker, das Firmware-Versionsformat, die VACK-Codes und den Gruppenplaner.

```bash
C=components/victron_vecan
g++ -std=gnu++20 -Wall -Wextra -Werror -fsanitize=address,undefined -I tests/stubs tests/test_hub.cpp \
  $C/victron_vecan.cpp $C/number/*.cpp $C/sensor/*.cpp $C/switch/victron_vecan_vreg_switch.cpp \
  $C/text_sensor/*.cpp -o test_hub && ./test_hub
```

Prüft die Logik von Hub und Plattformen gegen kleine ESPHome-Attrappen (`tests/stubs`): Schreiben von
Bitfeldern, Sicherungsnamen, NACKs, Abfrage, Sendefehler, „nicht verfügbar“-Werte, VREG-Timeout.

Die CI baut zusätzlich [`test/test-esp32.yaml`](test/test-esp32.yaml) (alle Optionen und
Plattformen) und [`test/test-esp32-minimal.yaml`](test/test-esp32-minimal.yaml) (nur der Hub) und
[`test/test-esp32-two-hubs.yaml`](test/test-esp32-two-hubs.yaml) (zwei Batterien).

---

## Ausblick

- [x] BMS-Relais als Schalter, generische VREG-Sensoren, Gerätezustand als Text, Einstellungen als number
- [x] Fast-Packet-VREGs, Gerätename per ISO-Request und VREG `0x010B`
- [x] ISO Address Claim, feste BMS-Adresse für mehrere Batterien
- [x] CI: Host-Tests, Voll- und Minimal-Build, wöchentlich, Frühwarnung gegen ESPHome-dev
- [x] Alle dokumentierten Batteriemonitor-, Alarm- und Relais-Einstellungen als Vorlagen; Befehle als
  Buttons, Relais-Modus als select, dokumentierte BMS-Bitfelder als Binärsensoren, Firmware/Seriennummer/Produkt-ID
- [x] Schreiben mit number, switch und text am Lynx Smart BMS getestet
- [ ] Test am Lynx Smart BMS: Buttons; Relais schalten braucht ein anderes Gerät (der Lynx lehnt `0x034E` ab)
- [x] Gruppenabfragen per Maske (`group_requests`, experimentell)
- [x] Gruppenabfragen am Lynx Smart BMS 500 getestet
- [x] Bedeutung von `0x2102` (BMS-Zustand, `text_sensor` `bms_state`)
- [ ] Bedeutung der einzelnen `0x2107`-Alarmfelder und der GX-Register `0x200E`/`0x201C` — nicht öffentlich dokumentiert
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
