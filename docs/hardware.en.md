# Hardware

[Deutsch](hardware.de.md)

As of firmware V1.0.0, wiring of 2026-12-20.

## Bill of materials

| Component | Model / specification | Qty |
|---|---|---:|
| Microcontroller & LTE modem | Waveshare ESP32-S3-A7670E-4G V2.0 (ESP32-S3R8, 16 MB flash, A7670E-FASE modem) | 1 |
| Battery | Sony/Murata US18650VTC6, 3000 mAh, 18650 | 1 |
| SIM card | Prepaid, Vodafone network (here: Lidl Connect), PIN disabled | 1 |
| External LTE antenna | Bingfu 4G LTE, 8 dBi, passive, 698–2700 MHz, SMA plug | 1 |
| Antenna adapter | Vecys U.FL (IPEX1) to SMA female, RG178, 4 in (≈10 cm), 50 Ω, panel mount | 1 |
| Temperature & humidity sensor | DHT22 (inside) | 1 |
| Temperature sensor | DS18B20 waterproof, 1 m cable ("Sensor 1") | 1 |
| Temperature sensor | DS18B20 waterproof, 5 m cable ("Sensor 2") | 1 |
| Pull-up resistor | 4.7 kΩ for the 1-Wire bus | 1 |
| Voltage divider | 10 kΩ, for mains detection | 2 |
| Battery gauge | MAX17048 (on the board) | – |
| Storage | microSD card, FAT32 (here 32 GB) | 1 |
| Power supply | USB power supply 5 V, at least 1 A, USB-C cable | 1 |
| Enclosure | LeMotech ABS project box, 158 × 90 × 60 mm, IP65 | 1 |
| Cable gland | shared gland for the sensor cables | 1 |

## Pinout

| Component | Signal | GPIO / connection | Board pin | Firmware (`config_hardware.h`) |
|---|---|---|---|---|
| DHT22 | VCC | 3.3 V | 3 | – |
| DHT22 | DATA | GPIO3 | 24 | `DHT_PIN = 3` |
| DHT22 | GND | GND | 2 | – |
| DS18B20 (both) | VCC | 3.3 V | 1 | – |
| DS18B20 (both) | DATA | GPIO7 | 19 | `ONEWIRE_PIN = 7` |
| DS18B20 (both) | GND | GND | 5 | – |
| Mains detection | input | 5 V header | 35 | – |
| Mains detection | ADC | GPIO2 | 16 | `MAINS_ADC_PIN = 2` |
| Mains detection | GND | GND | 37 | – |
| MAX17048 (internal) | I²C SDA / SCL | GPIO15 / GPIO16 | – | `GAUGE_SDA = 15`, `GAUGE_SCL = 16` |
| Modem (internal) | UART RX / TX | GPIO17 / GPIO18 | – | `MODEM_RX = 17`, `MODEM_TX = 18` |
| Modem (internal) | supply switch | GPIO21 | – | `MODEM_POWER_PIN = 21` |
| microSD (internal) | CLK / CMD / D0 | GPIO5 / GPIO4 / GPIO6 | – | `SD_CLK`, `SD_CMD`, `SD_DATA` (1-bit) |
| LTE antenna | RF | U.FL "LTE" | – | – |
| GNSS antenna | – | U.FL "GNSS" | – | **left unconnected**, GPS is not used |

The board pin numbers come from the wiring and were not cross-checked against the Waveshare pinout. **GPIO21** switches the modem supply and is reserved for it. **GPIO33–37** belong to the PSRAM on the ESP32-S3R8 and cannot be used.

## Wiring

**DS18B20 (1 m and 5 m):** both sensors in parallel on one bus with one shared pull-up.

```
3.3 V ──[4.7 kΩ]──┬── GPIO7 (DATA, both sensors)
```

Sensors are identified by their 1-Wire address (`SENSOR_SHORT` = Sensor 1, `SENSOR_LONG` = Sensor 2 in `config_hardware.h`). For new sensors, the serial command `SENSOREN` lists the addresses.

**Mains detection:** 1:1 voltage divider from the 5 V header to GPIO2 (2.5 V at the ADC for 5 V).

```
5 V ──[10 kΩ]──┬──[10 kΩ]── GND
               │
             GPIO2
```

The 5 V header also carries voltage on battery. The firmware therefore uses the header **and** the battery voltage: mains = header at least 4.40 V and at least 320 mV above the battery; battery = below 4.40 V or at most 300 mV difference. Verified on the device with power supply and outage tests (V1.3.8 and later).

**DHT22:** connected directly. Most DHT22 modules have a pull-up on board; a bare sensor needs 4.7–10 kΩ from DATA to 3.3 V.

## DIP switches (important)

| Switch | Position | Reason |
|---|---|---|
| USB | **OFF** | Otherwise the USB hub draws ~80 mA all the time. |
| 4G | **OFF** | Only then can the firmware cut the modem supply via GPIO21. |

With both OFF, ~11 mA was measured on battery; with the hub ON ~90 mA. Nothing needs to be changed for flashing over USB.

## Power supply and battery

- USB power supply 5 V, at least 1 A; the header then sees 4.5–4.9 V, above the 4.40 V detection threshold.
- The battery is charged by the board's charger (ETA6098) to a fixed 4.2 V; there is no software charge limit.
- Runtime on a power cut: about 8–11 days, up to about 2 weeks in long outages (stretched intervals). Cold shortens it.
- Battery % comes from a voltage curve measured on the device (`BATT_CURVE`), because the MAX17048 is not calibrated for this cell. It reads high while charging.
- Replace the battery after about 3 years (ageing 10–20 % per year).

## Mobile

- Calls run over LTE/VoLTE (checked with `AT+CPSI?` during a call); the 2G shutdown does not affect the device.
- Measured signal with the external antenna: CSQ 19–23, RSRP about −101 to −104 dBm.
- The SIM PIN must be disabled.
- **Prepaid validity:** with Lidl Connect validity depends on the last top-up (per support: 6 months for €5–15, 12 months above). Top up once a year. The DEBUG mail shows the balance (weekly `*106#` query).

## Photos

![Complete set](photos/komplett.jpg)

*Enclosure, LTE antenna, DS18B20 probes (1 m and 5 m), USB cable, power supply.*

![Inside](photos/aufbau.jpg)

*Inside: board with speaker, SD card and modem, antenna adapter, cable gland. The loose U.FL cable on the right is the GNSS connector; it stays unconnected on purpose.*

![Antenna and DHT22](photos/antenne-dht22.jpg)

*SMA antenna feed-through and the DHT22, mounted outside the enclosure so it measures room air.*
