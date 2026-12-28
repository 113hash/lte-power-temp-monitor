# Hardware

[English](hardware.en.md)

Stand: Firmware V1.0.0, Verkabelung vom 20.12.2026.

## Stückliste

| Komponente | Modell / Spezifikation | Anzahl |
|---|---|---:|
| Mikrocontroller & LTE-Modem | Waveshare ESP32-S3-A7670E-4G V2.0 (ESP32-S3R8, 16 MB Flash, Modem A7670E-FASE) | 1 |
| Akku | Sony/Murata US18650VTC6, 3.000 mAh, 18650 | 1 |
| SIM-Karte | Prepaid, Vodafone-Netz (hier: Lidl Connect), PIN deaktiviert | 1 |
| LTE-Antenne extern | Bingfu 4G LTE, 8 dBi, passiv, 698–2700 MHz, SMA-Stecker | 1 |
| Antennenadapter | Vecys U.FL (IPEX1) auf SMA-Buchse, RG178, 4 Zoll (≈10 cm), 50 Ω, Gehäusedurchführung | 1 |
| Temperatur- und Feuchtesensor | DHT22 (innen) | 1 |
| Temperatursensor | DS18B20 wasserdicht, 1 m Kabel („Sensor 1“) | 1 |
| Temperatursensor | DS18B20 wasserdicht, 5 m Kabel („Sensor 2“) | 1 |
| Pull-up-Widerstand | 4,7 kΩ für den 1-Wire-Bus | 1 |
| Spannungsteiler | 10 kΩ, für die Netzstrom-Erkennung | 2 |
| Akkumessung | MAX17048 (auf dem Board) | – |
| Datenspeicher | microSD-Karte, FAT32 (hier 32 GB) | 1 |
| Stromversorgung | USB-Netzteil 5 V, mindestens 1 A, USB-C-Kabel | 1 |
| Gehäuse | LeMotech ABS Projektbox, 158 × 90 × 60 mm, IP65 | 1 |
| Kabeldurchführung | gemeinsame Durchführung für die Sensorkabel | 1 |

## Pinbelegung

| Komponente | Signal | GPIO / Anschluss | Board-Pin | Firmware (`config_hardware.h`) |
|---|---|---|---|---|
| DHT22 | VCC | 3,3 V | 3 | – |
| DHT22 | DATA | GPIO3 | 24 | `DHT_PIN = 3` |
| DHT22 | GND | GND | 2 | – |
| DS18B20 (beide) | VCC | 3,3 V | 1 | – |
| DS18B20 (beide) | DATA | GPIO7 | 19 | `ONEWIRE_PIN = 7` |
| DS18B20 (beide) | GND | GND | 5 | – |
| Netzstrom-Erkennung | Eingang | 5-V-Header | 35 | – |
| Netzstrom-Erkennung | ADC | GPIO2 | 16 | `MAINS_ADC_PIN = 2` |
| Netzstrom-Erkennung | GND | GND | 37 | – |
| MAX17048 (intern) | I²C SDA / SCL | GPIO15 / GPIO16 | – | `GAUGE_SDA = 15`, `GAUGE_SCL = 16` |
| Modem (intern) | UART RX / TX | GPIO17 / GPIO18 | – | `MODEM_RX = 17`, `MODEM_TX = 18` |
| Modem (intern) | Versorgungsschalter | GPIO21 | – | `MODEM_POWER_PIN = 21` |
| microSD (intern) | CLK / CMD / D0 | GPIO5 / GPIO4 / GPIO6 | – | `SD_CLK`, `SD_CMD`, `SD_DATA` (1-Bit) |
| LTE-Antenne | RF | U.FL „LTE“ | – | – |
| GNSS-Antenne | – | U.FL „GNSS“ | – | **bleibt frei**, GPS wird nicht genutzt |

Die Board-Pin-Nummern stammen aus der Verkabelung und sind nicht mit dem Waveshare-Pinout gegengeprüft. **GPIO21** schaltet die Modem-Versorgung und ist dafür reserviert. **GPIO33–37** sind beim ESP32-S3R8 vom PSRAM belegt und nicht nutzbar.

## Verdrahtung

**DS18B20 (1 m und 5 m):** beide Sensoren parallel am selben Bus, ein gemeinsamer Pull-up.

```
3,3 V ──[4,7 kΩ]──┬── GPIO7 (DATA, beide Sensoren)
```

Die Sensoren werden über ihre 1-Wire-Adresse zugeordnet (`SENSOR_SHORT` = Sensor 1, `SENSOR_LONG` = Sensor 2 in `config_hardware.h`). Bei neuen Sensoren zeigt der serielle Befehl `SENSOREN` die Adressen an.

**Netzstrom-Erkennung:** Spannungsteiler 1:1 vom 5-V-Header auf GPIO2 (bei 5 V liegen 2,5 V am ADC).

```
5 V ──[10 kΩ]──┬──[10 kΩ]── GND
               │
             GPIO2
```

Der 5-V-Header führt auch im Akkubetrieb Spannung. Die Firmware wertet deshalb Header- **und** Akkuspannung aus: Netzstrom gilt als vorhanden bei mindestens 4,40 V am Header und mindestens 320 mV über der Akkuspannung. Akkubetrieb gilt unter 4,40 V oder bei höchstens 300 mV Abstand. Das ist am Gerät mit Netzteil und Stromausfall-Tests geprüft (V1.3.8 und später).

**DHT22:** direkt angeschlossen. Die meisten DHT22-Module haben einen Pull-up auf der Platine. Ein nackter Sensor braucht 4,7–10 kΩ von DATA nach 3,3 V.

## DIP-Schalter (wichtig)

| Schalter | Stellung | Grund |
|---|---|---|
| USB | **OFF** | Der USB-Hub zieht sonst ~80 mA dauerhaft. |
| 4G | **OFF** | Nur so kann die Firmware das Modem über GPIO21 stromlos schalten. |

Mit beiden OFF wurden ~11 mA im Akkubetrieb gemessen, mit Hub ON ~90 mA. Zum Flashen über USB muss nichts umgestellt werden.

## Stromversorgung und Akku

- USB-Netzteil 5 V, mindestens 1 A. Am Header kommen damit 4,5–4,9 V an, über der Erkennungsschwelle von 4,40 V.
- Der Akku wird vom Board-Lader (ETA6098) fest auf 4,2 V geladen. Eine Ladegrenze per Software gibt es nicht.
- Laufzeit bei Stromausfall: etwa 8–11 Tage, bei langen Ausfällen bis etwa 2 Wochen (die Intervalle werden gestreckt). Kälte verkürzt sie.
- Der Akkustand in % kommt aus einer am Gerät gemessenen Spannungskurve (`BATT_CURVE`), weil der MAX17048 für diese Zelle nicht kalibriert ist. Während des Ladens zeigt er zu hoch an.
- Akku nach etwa 3 Jahren tauschen (Alterung 10–20 % pro Jahr).

## Mobilfunk

- Anrufe laufen über LTE/VoLTE (geprüft mit `AT+CPSI?` während eines Anrufs). Die 2G-Abschaltung betrifft das Gerät nicht.
- Gemessenes Signal mit externer Antenne: CSQ 19–23, RSRP etwa −101 bis −104 dBm.
- SIM-PIN muss deaktiviert sein.
- **Prepaid-Gültigkeit beachten:** Bei Lidl Connect hängt die Gültigkeit an der letzten Aufladung (laut Support-Auskunft 6 Monate bei 5–15 €, 12 Monate darüber). Also jährlich aufladen. Den Kontostand zeigt die DEBUG-Mail, die Abfrage läuft wöchentlich über `*106#`.

## Fotos

![Komplettset](photos/komplett.jpg)

*Gehäuse, LTE-Antenne, DS18B20-Fühler (1 m und 5 m), USB-Kabel, Netzteil.*

![Innenaufbau](photos/aufbau.jpg)

*Innenaufbau: Board mit Lautsprecher, SD-Karte und Modem, Antennenadapter, Kabeldurchführung. Das lose U.FL-Kabel rechts ist der GNSS-Anschluss, er bleibt absichtlich frei.*

![Antenne und DHT22](photos/antenne-dht22.jpg)

*SMA-Durchführung der Antenne und der DHT22, außen am Gehäuse montiert, damit er die Raumluft misst.*
