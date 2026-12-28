# Installation und Inbetriebnahme

[English](installation.en.md)

## 1. Arduino einrichten

- Arduino IDE 2.x oder `arduino-cli`
- Boardpaket **esp32 by Espressif, Version 4.0.0** (andere Versionen sind nicht getestet)
- Bibliotheken (Bibliotheksverwalter):

| Bibliothek | getestete Version |
|---|---|
| ReadyMail (Mobizt) | 0.4.2 |
| ArduinoJson (Benoît Blanchon) | 7.4.2 |
| DHT sensor library (Adafruit) | 1.4.7 |
| Adafruit Unified Sensor | 1.2.0 |
| OneWire | 2.3.8 |
| DallasTemperature | 4.1.0 |

## 2. Board-Einstellungen

| Einstellung | Wert |
|---|---|
| Board | ESP32S3 Dev Module |
| Flash Size | 16MB (128Mb) |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| PSRAM | OPI PSRAM |
| USB CDC On Boot | Enabled (für den seriellen Monitor über USB) |

Mit `arduino-cli`:

```
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB" PowerTempMonitor
arduino-cli upload  --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB" -p /dev/ttyACM0 PowerTempMonitor
```

## 3. Konfigurieren

Im Ordner `PowerTempMonitor/`:

1. `config_secrets.example.h` → `config_secrets.h` kopieren:
   - bis zu 5 WLAN-Netze (das stärkste in Reichweite wird genommen)
   - Absender-Adresse und **App-Passwort** bei mailbox.org (der SMTP-Server ist in `mail.cpp` fest eingetragen: `smtp.mailbox.org:465`)
2. `config_users.example.h` → `config_users.h` kopieren:
   - bis zu 4 Kontakte `{"+49…", "mail@…", INFO|DEBUG}`, Telefonnummer international mit `+`
   - **mindestens ein Kontakt `DEBUG`**: nur DEBUG-Kontakte bekommen technische Meldungen und dürfen Kontakte per SMS ändern
3. `config_hardware.h` prüfen: Pins, Adressen der DS18B20 (`SENSOREN` im seriellen Monitor zeigt sie), USSD-Code für das Guthaben (`*106#` im Vodafone-Netz, `""` = aus)
4. Optional `texte.h`: alle SMS-, Mail- und Absendertexte (Deutsch)
5. Optional `settings_default.h`: Standardwerte (zur Laufzeit per SMS änderbar, siehe [bedienung.de.md](bedienung.de.md))

`config_secrets.h` und `config_users.h` sind in `.gitignore`.

## 4. Flashen und erster Start

1. SIM ohne PIN einlegen, Antenne an „LTE“, microSD (FAT32) einlegen, Akku einsetzen.
2. DIP-Schalter **USB OFF, 4G OFF**.
3. Per USB flashen, seriellen Monitor mit 115200 Baud öffnen.
4. Erwartete Zeilen: `Power Temp Monitor V1.0.0 | SD=1 NVS=1 config=1 WDT=1`, `[MODEM] registriert`, `Uhrzeit vom Mobilfunknetz gesetzt`, `Ansagen im Modem bereit`.
5. Nach 1 Minute kommt die Start-Mail an die DEBUG-Kontakte.

Auf einer leeren Karte legt die Firmware `/monitor/config/settings.json` mit den Standardwerten selbst an.

## 5. Abnahmetest

| Test | Erwartung |
|---|---|
| SMS `STATUS` | Status-SMS innerhalb von ~30 s |
| Anruf von einem Kontakt | wird abgewiesen, Status-SMS nach 10–20 s |
| SMS `GUTHABEN` | Antwort mit Kontostand |
| SMS `TEST STROM`, nach dem ersten Anruf `STOP` | Test-SMS, Anruf mit Ansage, danach keine weiteren Anrufe |
| SMS `TEST TEMP` | Test-SMS, Anruf mit der Temperatur-Ansage |
| Netzteil 15 min abziehen | nach 10 min SMS/Mail „Strom aus“, nach dem Einstecken Entwarnung |

## 6. Ansagen

Die Ansagen sind in der Firmware eingebaut (`audio_data.h`) und werden beim Start einmal ins Modem kopiert. Jede Datei: 2 s Stille, dann die Ansage dreimal mit 3 s Pause. Fertige Ansagen liegen in [`audio/`](../audio/README.md), Texte, Quellen und Lizenzen stehen dort:

- **Englisch** (Standard, Frauenstimme „Amy“): „Attention! Power failure detected. …“ und „Attention! Low temperature detected. …“
- **Deutsch** (Männerstimme „Thorsten“): „Achtung! Stromausfall festgestellt. Die Stromversorgung ist seit einer Stunde ausgefallen. …“ und „Achtung! Niedrige Temperatur festgestellt. Es besteht Frostgefahr. …“

Auf Deutsch umstellen, dann neu flashen:

```
python3 tools/amr_to_header.py audio/de/strom.amr audio/de/temp.amr > PowerTempMonitor/audio_data.h
```

Die Strom-Ansage sagt „seit einer Stunde“, passend zu `POWER_CALL_MIN = 60`. Wer den Wert ändert, sollte die Ansage neu erzeugen.

**Eigene Ansagen** (eigene Stimme, anderer Text oder ein externes TTS-Tool; bei Online-Diensten auf die Lizenz achten, wenn das Ergebnis veröffentlicht wird):

1. `amrnb-enc` aus [opencore-amr](https://sourceforge.net/projects/opencore-amr/) bauen (`./configure && make`, der Encoder liegt unter `test/amrnb-enc`). Das ffmpeg aus Ubuntu kann kein AMR-NB.
2. Eigene Aufnahme: z. B. unter Ubuntu mit Headset `arecord -f S16_LE -r 16000 -c 1 strom_neu.wav` (Strg+C beendet), ebenso `temp_neu.wav`. Die Ansage nur **einmal** sprechen. Dann:

   `AMRNB_ENC=/pfad/zu/amrnb-enc tools/make_announcements.sh strom_neu.wav temp_neu.wav`

   Das Skript schneidet Stille ab, filtert auf Telefonband, gleicht die Lautstärke an, baut Pausen und Wiederholungen und schreibt `audio_data.h` neu.
3. Synthetische Stimme mit neuem Text: Texte oben im Skript anpassen, [Piper](https://github.com/rhasspy/piper) und eine Stimme laden, dann

   `AMRNB_ENC=… PIPER=/pfad/zu/piper PIPER_VOICE=/pfad/zu/de_DE-thorsten-low.onnx tools/make_announcements.sh de` (oder `en`)
4. Neu flashen. Die alten Dateien im Modem werden automatisch ersetzt.

## 7. Logiktest (optional)

```
cd tests && g++ -std=c++17 -I../PowerTempMonitor logic_test.cpp -o /tmp/lt && /tmp/lt
```
