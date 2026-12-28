# Installation and commissioning

[Deutsch](installation.de.md)

## 1. Arduino setup

- Arduino IDE 2.x or `arduino-cli`
- Board package **esp32 by Espressif, version 4.0.0** (other versions are untested)
- Libraries (Library Manager):

| Library | tested version |
|---|---|
| ReadyMail (Mobizt) | 0.4.2 |
| ArduinoJson (Benoît Blanchon) | 7.4.2 |
| DHT sensor library (Adafruit) | 1.4.7 |
| Adafruit Unified Sensor | 1.2.0 |
| OneWire | 2.3.8 |
| DallasTemperature | 4.1.0 |

## 2. Board settings

| Setting | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| Flash Size | 16MB (128Mb) |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| PSRAM | OPI PSRAM |
| USB CDC On Boot | Enabled (serial monitor over USB) |

With `arduino-cli`:

```
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB" PowerTempMonitor
arduino-cli upload  --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB" -p /dev/ttyACM0 PowerTempMonitor
```

## 3. Configuration

In the `PowerTempMonitor/` folder:

1. Copy `config_secrets.example.h` → `config_secrets.h`:
   - up to 5 Wi-Fi networks (the strongest in range is used)
   - sender address and **app password** at mailbox.org (the SMTP server is fixed in `mail.cpp`: `smtp.mailbox.org:465`)
2. Copy `config_users.example.h` → `config_users.h`:
   - up to 4 contacts `{"+49…", "mail@…", INFO|DEBUG}`, phone in international format with `+`
   - **at least one `DEBUG` contact**: only DEBUG contacts get technical messages and may change contacts by SMS
3. Check `config_hardware.h`: pins, DS18B20 addresses (`SENSOREN` in the serial monitor lists them), USSD code for the balance (`*106#` on the Vodafone network, `""` = off)
4. Optional `texte.h`: all SMS, mail and sender texts (German)
5. Optional `settings_default.h`: defaults (changeable at runtime by SMS, see [operation.en.md](operation.en.md))

`config_secrets.h` and `config_users.h` are in `.gitignore`.

## 4. Flashing and first start

1. Insert the SIM without PIN, antenna on "LTE", microSD (FAT32), battery.
2. DIP switches **USB OFF, 4G OFF**.
3. Flash over USB, open the serial monitor at 115200 baud.
4. Expected lines: `Power Temp Monitor V1.0.0 | SD=1 NVS=1 config=1 WDT=1`, `[MODEM] registriert`, `Uhrzeit vom Mobilfunknetz gesetzt`, `Ansagen im Modem bereit`.
5. After 1 minute the startup mail goes to the DEBUG contacts.

On an empty card the firmware creates `/monitor/config/settings.json` with the defaults.

## 5. Acceptance test

| Test | Expected |
|---|---|
| SMS `STATUS` | status SMS within ~30 s |
| call from a contact | rejected, status SMS after 10–20 s |
| SMS `GUTHABEN` | reply with the balance |
| SMS `TEST STROM`, `STOP` after the first call | test SMS, call with announcement, no further calls |
| SMS `TEST TEMP` | test SMS, call with the temperature announcement |
| unplug the power supply for 15 min | "Strom aus" SMS/mail after 10 min, all-clear after plugging in |

## 6. Announcements

The announcements are built into the firmware (`audio_data.h`) and copied into the modem once at startup. Each file: 2 s silence, then the message three times with 3 s pauses. Ready-made announcements are in [`audio/`](../audio/README.md), with texts, sources and licenses:

- **English** (default, female voice "Amy"): "Attention! Power failure detected. The mains supply has been off for one hour. …" and "Attention! Low temperature detected. There is a risk of frost. …"
- **German** (male voice "Thorsten"): "Achtung! Stromausfall festgestellt. …" and "Achtung! Niedrige Temperatur festgestellt. …"

Switch to German, then reflash:

```
python3 tools/amr_to_header.py audio/de/strom.amr audio/de/temp.amr > PowerTempMonitor/audio_data.h
```

The power message says "one hour", matching `POWER_CALL_MIN = 60`. If you change that setting, regenerate the message.

**Your own announcements** (own voice, other text or an external TTS tool; check the license of online services if you publish the result):

1. Build `amrnb-enc` from [opencore-amr](https://sourceforge.net/projects/opencore-amr/) (`./configure && make`, the encoder is `test/amrnb-enc`); Ubuntu's ffmpeg has no AMR-NB encoder.
2. Own recording: e.g. on Ubuntu with a headset `arecord -f S16_LE -r 16000 -c 1 strom_neu.wav` (Ctrl+C stops), likewise `temp_neu.wav`. Speak the message **once**. Then:

   `AMRNB_ENC=/path/to/amrnb-enc tools/make_announcements.sh strom_neu.wav temp_neu.wav`

   The script trims silence, filters to telephone band, normalises, adds pauses and repeats, and rewrites `audio_data.h`.
3. Synthetic voice with new text: edit the texts at the top of the script, get [Piper](https://github.com/rhasspy/piper) and a voice, then

   `AMRNB_ENC=… PIPER=/path/to/piper PIPER_VOICE=/path/to/en_US-amy-low.onnx tools/make_announcements.sh en` (or `de`)
4. Reflash; old files in the modem are replaced automatically.

## 7. Logic test (optional)

```
cd tests && g++ -std=c++17 -I../PowerTempMonitor logic_test.cpp -o /tmp/lt && /tmp/lt
```
