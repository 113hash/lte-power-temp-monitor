# Power Temp Monitor

[Deutsch](README.md) · **English**

The Power Temp Monitor watches a house that is not lived in all the time. It monitors **mains power** and **temperature** around the clock and reports problems on its own by **SMS, e-mail and phone call with a voice announcement**. Its own battery and SIM card keep it running during power cuts and without Wi-Fi. All messages to users are in German.

Firmware: **V1.0.0** · Hardware: Waveshare ESP32-S3-A7670E-4G V2.0 · Arduino-ESP32 core 4.0.0

![Build](docs/photos/komplett.jpg)

## Features

- **Power cut** detected in about 0.5 s. SMS and mail to all contacts after 10 minutes, calls with announcement after 60 minutes, reminders every 2 hours (at most 10 a day), all-clear when power returns.
- **Temperature** inside (DHT22, with humidity) and on two external probes (DS18B20, 1 m and 5 m cable), every 5 minutes. Warning levels at 13, 11 and 8 °C; calls from 8 °C; all-clear on recovery.
- **Calls**: every contact is called twice in a row, so the call breaks through "Do not disturb". An announcement is played, also onto voicemail. A synthetic German voice is included; your own recordings can be built in with one script. `STOP` by SMS ends the call round.
- **Two contact levels**: INFO gets short, plain texts; DEBUG gets technical details. Up to 4 contacts, changeable by SMS (`USER`).
- **Status any time**: a call from a known number is rejected and answered with a status SMS; or send `STATUS`.
- **Battery operation** about 8–11 days, up to about 2 weeks in long outages (modem unpowered between polls, ~11 mA measured).
- **Self-monitoring**: weekly restart with modem self-test, check SMS, monthly report by mail, prepaid balance query, notice when Wi-Fi or mobile is down for more than 12 hours.
- **Data logging** on microSD: measurements kept 10 years, logs 1 year.

## Documentation

| Document | Contents |
|---|---|
| [docs/hardware.en.md](docs/hardware.en.md) | Bill of materials, pinout, wiring, DIP switches, power supply |
| [docs/installation.en.md](docs/installation.en.md) | Arduino setup, configuration, flashing, commissioning |
| [docs/operation.en.md](docs/operation.en.md) | SMS commands, settings, alarm logic, storage, limits |
| [docs/quick-guide.en.md](docs/quick-guide.en.md) | Simple guide for INFO contacts (to hand out) |
| [docs/kurzanleitung.de.md](docs/kurzanleitung.de.md) | The same guide in German |
| [CHANGELOG.md](CHANGELOG.md) | Changes per version |

## Quick start

1. Build the hardware as in [docs/hardware.en.md](docs/hardware.en.md). **DIP switches "USB" and "4G" OFF.**
2. Copy `config_secrets.example.h` to `config_secrets.h` and fill it in (Wi-Fi, mail); same for `config_users.example.h` → `config_users.h` (phone numbers, mails, INFO/DEBUG).
3. Flash with Arduino-ESP32 core **4.0.0** and the settings in [docs/installation.en.md](docs/installation.en.md).
4. Test: `STATUS`, `TEST STROM`, `TEST TEMP`, call it once, unplug the power supply briefly.

## Repository

```
PowerTempMonitor/   firmware (Arduino sketch)
tools/                   make_announcements.sh + amr_to_header.py (announcements), diagnostics/ (power and sleep test sketches)
audio/                   ready-made announcements EN/DE (synthetic voices, credits in audio/README.md)
tests/                   logic test (host, g++)
docs/                    documentation, photos, archive (original specification)
```

`config_secrets.h` and `config_users.h` are in `.gitignore` and are never committed.

## Notes

- **Not a certified alarm system.** This is a hobby project; it does not replace a fire or intrusion alarm or regular checks on site. In a wide-area blackout the mobile network may fail too.
- **Security:** commands are only accepted from configured numbers, but there is no further authentication. Caller IDs can be spoofed, so keep the monitor's phone number private.

## License

[MIT](LICENSE) for the code. The announcements in `audio/` and `audio_data.h` were generated with [Piper](https://github.com/rhasspy/piper) and have their own licenses (English voice "Amy": CC BY-SA 4.0, German voice "Thorsten": CC0), see [audio/README.md](audio/README.md).
