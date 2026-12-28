# Power Temp Monitor

**Deutsch** · [English](README.en.md)

Der Power Temp Monitor ist ein Überwachungsgerät für ein Haus, das nicht dauerhaft bewohnt ist. Er überwacht rund um die Uhr **Netzstrom** und **Temperatur** und meldet Probleme selbstständig per **SMS, E-Mail und Anruf mit Sprachansage**. Ein eigener Akku und eine eigene SIM-Karte halten ihn auch bei Stromausfall und ohne WLAN in Betrieb.

Firmware: **V1.0.0** · Hardware: Waveshare ESP32-S3-A7670E-4G V2.0 · Arduino-ESP32-Core 4.0.0

![Aufbau](docs/photos/komplett.jpg)

## Funktionen

- **Stromausfall** wird in etwa 0,5 s erkannt. Nach 10 Minuten gehen SMS und Mail an alle Kontakte, nach 60 Minuten kommen Anrufe mit Ansage. Danach folgen alle 2 Stunden Erinnerungen (höchstens 10 am Tag), bei Rückkehr des Stroms eine Entwarnung.
- **Temperatur** innen (DHT22, mit Luftfeuchte) und an zwei externen Fühlern (DS18B20, 1 m und 5 m), gemessen alle 5 Minuten. Die Warnstufen liegen bei 13, 11 und 8 °C, ab 8 °C wird angerufen. Bei Erholung kommt eine Entwarnung.
- **Anrufe**: Jeder Kontakt wird zweimal kurz hintereinander angerufen, damit der Anruf auch bei „Nicht stören“ durchkommt. Eine Ansage wird abgespielt, auch auf die Mailbox. Mitgeliefert ist eine synthetische deutsche Stimme, eigene Aufnahmen lassen sich mit einem Skript einbauen. `STOP` per SMS beendet die Anrufrunde.
- **Zwei Kontaktstufen**: INFO bekommt kurze, verständliche Texte, DEBUG technische Details. Bis zu 4 Kontakte, änderbar per SMS (`USER`).
- **Status jederzeit**: Ein Anruf von einer bekannten Nummer wird abgewiesen, dann kommt eine Status-SMS zurück. Alternativ geht das per SMS mit `STATUS`.
- **Akkubetrieb** etwa 8–11 Tage, bei langen Ausfällen bis etwa 2 Wochen. Das Modem ist zwischen den Abfragen stromlos (gemessen ~11 mA).
- **Selbstüberwachung**: wöchentlicher Neustart mit Modem-Selbsttest, Kontroll-SMS, Monatsbericht per Mail, Guthabenabfrage, Hinweis bei WLAN- oder Mobilfunkausfall über 12 Stunden.
- **Datenaufzeichnung** auf microSD: Messwerte 10 Jahre, Logs 1 Jahr.

## Dokumentation

| Dokument | Inhalt |
|---|---|
| [docs/hardware.de.md](docs/hardware.de.md) | Stückliste, Pinbelegung, Verdrahtung, DIP-Schalter, Stromversorgung |
| [docs/installation.de.md](docs/installation.de.md) | Arduino einrichten, konfigurieren, flashen, Inbetriebnahme |
| [docs/bedienung.de.md](docs/bedienung.de.md) | SMS-Befehle, Einstellungen, Alarmlogik, Speicher, Grenzen |
| [docs/kurzanleitung.de.md](docs/kurzanleitung.de.md) | Einfache Anleitung für INFO-Kontakte (zum Weitergeben) |
| [docs/quick-guide.en.md](docs/quick-guide.en.md) | Dieselbe Anleitung auf Englisch |
| [CHANGELOG.md](CHANGELOG.md) | Änderungen je Version |

## Schnellstart

1. Hardware nach [docs/hardware.de.md](docs/hardware.de.md) aufbauen. **DIP-Schalter „USB“ und „4G“ auf OFF.**
2. `config_secrets.example.h` nach `config_secrets.h` kopieren und ausfüllen (WLAN, Mail). Dasselbe mit `config_users.example.h` → `config_users.h` (Telefonnummern, Mails, INFO/DEBUG).
3. Mit Arduino-ESP32-Core **4.0.0** und den Einstellungen aus [docs/installation.de.md](docs/installation.de.md) flashen.
4. Testen: `STATUS`, `TEST STROM`, `TEST TEMP`, einmal anrufen, Netzteil kurz abziehen.

## Repository

```
PowerTempMonitor/   Firmware (Arduino-Sketch)
tools/                   make_announcements.sh + amr_to_header.py (Ansagen), diagnostics/ (Strom- und Schlaftest-Sketche)
audio/                   Fertige Ansagen EN/DE (synthetische Stimmen, Quellen in audio/README.md)
tests/                   Logiktest (Host, g++)
docs/                    Dokumentation, Fotos, Archiv (ursprüngliche Spezifikation)
```

`config_secrets.h` und `config_users.h` stehen in `.gitignore` und werden nie eingecheckt.

## Hinweise

- **Kein zertifiziertes Alarmsystem.** Der Monitor ist ein Hobbyprojekt und ersetzt keine Brandmeldeanlage, keine Einbruchmeldeanlage und keine regelmäßige Kontrolle vor Ort. Bei einem großen Stromausfall kann auch das Handynetz ausfallen.
- **Sicherheit:** Befehle werden nur von eingetragenen Nummern angenommen, aber nicht zusätzlich geprüft. Absendernummern lassen sich fälschen, deshalb die Nummer des Monitors nicht veröffentlichen.

## Lizenz

[MIT](LICENSE) für den Code. Die Ansagen in `audio/` und `audio_data.h` sind mit [Piper](https://github.com/rhasspy/piper) erzeugt und haben eigene Lizenzen (englische Stimme „Amy“: CC BY-SA 4.0, deutsche Stimme „Thorsten“: CC0), Details in [audio/README.md](audio/README.md).
