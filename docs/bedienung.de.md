# Bedienung und Logik

[English](operation.en.md)

## Kontakte

Bis zu 4 Kontakte in `config_users.h`, jeweils mit Stufe:

- **INFO** bekommt kurze, verständliche Texte, z. B. für ältere Angehörige.
- **DEBUG** bekommt technische Texte, ausführliche Mails und die technischen Meldungen: Start-Mail, Sensorfehler, Mailfehler, WLAN oder Mobilfunk über 12 h gestört, Selbsttest.

Nur SMS und Anrufe von diesen Nummern werden beantwortet. Per SMS geänderte Kontakte (`USER`) werden im NVS gespeichert und gelten dann statt `config_users.h`.

## SMS-Befehle

Groß- und Kleinschreibung ist egal.

| Befehl | Wirkung |
|---|---|
| `STATUS` | Status-SMS: Strom, Temperaturen, Akku |
| *Anruf* | wird abgewiesen, dann kommt eine Status-SMS (höchstens alle 2 min) |
| `STATUS MAIL` / `STATUS ALL` | ausführlicher Status per Mail an sich selbst / an alle |
| `STATUS SMS ALL` | kurze Status-SMS an alle Kontakte |
| `STOP` | beendet die laufende Anrufrunde (Alarm-SMS laufen weiter) |
| `TEST STROM` / `TEST TEMP` | Probealarm: Test-SMS und Anrufrunde mit Ansage |
| `NETZ` | Netzbetreiber und Signal |
| `SPEICHER` | Zustand der SD-Karte |
| `GUTHABEN` | Prepaid-Guthaben per USSD |
| `USER LIST` | Kontakte anzeigen |
| `USER 2 +4917612345678 name@mail.de INFO` | Kontakt 2 setzen (oder `DEBUG`). Nur für DEBUG-Kontakte |
| `USER 2 DEL` / `USER RESET` | Kontakt löschen / zurück zu `config_users.h` |
| `GET SETTINGS` | alle Einstellungen per Mail |
| `GET NAME` / `SET NAME WERT` | eine Einstellung lesen / ändern (dauerhaft auf der SD-Karte) |
| `VALIDATE` | Einstellungen prüfen |
| `REBOOT` / `RESET` | Neustart / Neustart mit Standard-Einstellungen |
| `RESET MODEM` | Modem aus- und wieder einschalten |
| `HELP` | Befehlsliste |

Über den seriellen Monitor (115200 Baud) gehen außerdem `SETTINGS`, `SENSOREN`, `WLAN`, `MODEM` und direkte `AT…`-Befehle.

## Alarmlogik

**Strom**

- Erkennung über Header- und Akkuspannung, am Netz alle 200 ms. Ein Ausfall ab etwa 0,5 s wird erkannt.
- Nach 10 min (`POWER_SMS_MIN`): SMS und Mail an alle. Nach 60 min (`POWER_CALL_MIN`): Anrufrunde. Danach alle 120 min eine Erinnerung (`POWER_REMINDER_MIN`, höchstens `REMINDER_MAX_DAY` = 10 pro Tag).
- Strom 10 s stabil zurück: Entwarnung. Nach kurzen Ausfällen ohne SMS geht die Entwarnung nur an DEBUG.

**Temperatur**

- Alle 5 min gemessen, eine Stufe gilt erst nach 2 Messungen in Folge (`CONFIRM_SAMPLES`), Hysterese 0,5 °C.
- Stufen: unter 13 °C Hinweis, unter 11 °C Warnung, unter 8 °C Alarm mit Anruf (`AIR_TMIN1/2/3_X10`).
- `TEMP_ALARM_SENSORS` legt fest, welche Fühler alarmieren (1 innen, 2 Sensor 1, 4 Sensor 2, Summe). Es zählt der niedrigste.
- Liest ein nicht alarmierender externer Fühler 15 °C oder mehr (`WATER_CALL_VETO_X10`), wird nicht angerufen (Plausibilitätsprüfung).
- Wird Stufe 3 nach einer Erholung auf Stufe 2 erneut erreicht, ist das ein neuer Alarm.

**Anrufrunde**

- Jeder Kontakt in `CALL_MASK` wird zweimal hintereinander angerufen, Klingeldauer 25 s.
- Wird ein Anruf angenommen (Person oder Mailbox), läuft die Ansage, danach wird aufgelegt.
- Zwischen den Anrufen wird nach SMS geschaut, damit `STOP` sofort wirkt.
- Nimmt niemand ab, geht zum Schluss eine SMS an alle.

**Zustellung**

- Jede Warnung geht per SMS und per Mail. Eine zugestellte Kopie reicht: Kommt die Mail nicht durch, die SMS aber schon, wird nicht nachgeschickt.
- Bei Mailfehlern geht eine Ersatz-SMS raus. Ist WLAN oder Mobilfunk 12 h gestört, kommt ein Hinweis über den anderen Kanal.

## Zeitplan

| Was | Wann |
|---|---|
| Kontroll-SMS an alle | 1. November bis März und 10. Juli, 10 Uhr |
| Kontroll-SMS nur an DEBUG | 1. April bis Oktober, 10 Uhr |
| Monatsbericht per Mail | am 1., 8 Uhr |
| Neustart mit Modem-Selbsttest | sonntags 3 Uhr, nur am Netz und wenn nichts läuft |
| Guthabenabfrage | wöchentlich, am Netz |
| Aufräumen der SD-Karte | täglich, am Netz |

## Energie

- **Am Netz:** Das Modem ist dauernd an, SMS werden alle 10 s geprüft.
- **Stromausfall, erste 5 min:** Das Gerät bleibt wach (die meisten Ausfälle sind kurz), SMS werden alle 10 s geprüft.
- **Danach Tiefschlaf:** Stromprüfung jede Minute, Messung alle 5 min, das Modem wird für die SMS-Abfrage alle 15 min eingeschaltet, sonst ist es stromlos.
- **Ab 12 h Ausfall:** Die SMS-Abfrage verdoppelt sich nach 12, 24 und 48 h, bis auf 2 h. Messung und Stromprüfung werden bis zu viermal seltener.
- Gemessen etwa 11 mA im Schnitt. Laufzeit etwa 8–11 Tage, mit Streckung bis etwa 2 Wochen.

## Speicher (microSD)

```
/monitor/config/settings.json    Einstellungen (per SMS geändert)
/monitor/data/JJJJ/sample_*.csv  Messwerte (alle 5 min)
/monitor/logs/JJJJ/event_*.log   Ereignisse
/monitor/logs/JJJJ/debug_*.log   technisches Log
/monitor/monthly/                Monatsstatistik
```

Messwerte werden 10 Jahre aufbewahrt (`DATA_RETENTION_DAYS`), Debug-Logs 1 Jahr (`DEBUG_RETENTION_DAYS`), höchstens 16 GB (`LOG_LIMIT_MB`). Zustand und Kontakte liegen zusätzlich im NVS. Ohne SD-Karte läuft das Gerät weiter, zeichnet aber nichts auf.

## Einstellungen

Alle Werte sind ganze Zahlen, Temperaturen in Zehntel °C. Ändern mit `SET NAME WERT`.

| Name | Standard | Bereich | Bedeutung |
|---|---:|---|---|
| SAMPLE_MAINS_S / SAMPLE_BATTERY_S | 300 | 30–3600 | Messintervall am Netz / auf Akku (s) |
| SAMPLE_OFFLINE_S | 600 | 30–3600 | Messintervall ohne Netz und Mobilfunk |
| POWER_CHECK_MAINS_S / POWER_CHECK_BATTERY_S | 2 / 60 | | Stromprüfung (s) |
| POWER_FAST_MS | 200 | 50–2000 | schnelle Stromprüfung am Netz (ms) |
| POWER_SMS_MIN / POWER_CALL_MIN | 10 / 60 | | SMS / Anruf nach Ausfall (min) |
| POWER_REMINDER_MIN / REMINDER_MAX_DAY | 120 / 10 | | Erinnerungsintervall / pro Tag |
| POWER_RESTORE_S | 10 | 1–60 | Strom stabil bis zur Entwarnung (s) |
| OUTAGE_AWAKE_MIN | 5 | 0–60 | wach am Anfang eines Ausfalls (min) |
| AIR_TMIN1_X10 / 2 / 3 | 130 / 110 / 80 | | Temperaturstufen (13 / 11 / 8 °C) |
| HYSTERESIS_X10 / CONFIRM_SAMPLES | 5 / 2 | | Hysterese / Bestätigungsmessungen |
| WATER_CALL_VETO_X10 | 150 | | kein Anruf, wenn ein externer Fühler ≥ 15 °C liest |
| TEMP_ALARM_SENSORS | 1 | 1–7 | alarmierende Fühler (1 innen, 2 S1, 4 S2) |
| SMS_POLL_MAINS_S / SMS_POLL_BATTERY_S | 10 / 900 | | SMS-Abfrage (s) |
| CALL_RING_S / CALL_PAUSE_S | 25 / 15 | | Klingeldauer / Pause zwischen Anrufen (s) |
| CALL_MASK / CRITICAL_MASK / REMINDER_MASK / MONTHLY_MASK | 15 | 1–15 | Empfänger als Bitmaske (1 = Kontakt 1 … 8 = Kontakt 4) |
| LOW_BATT_PCT / CRIT_BATT_PCT | 20 / 10 | | Akkuwarnungen (%) |
| CHANNEL_ALERT_H | 12 | 1–168 | WLAN/Mobilfunk gestört bis zum Hinweis (h) |
| CHECK_SMS_MONTHS / DAY / HOUR / EXTRA | 3079 / 1 / 10 / 710 | | Kontroll-SMS (Monats-Bitmaske, Tag, Stunde, Zusatzdatum MMTT) |
| MONTH_REPORT_HOUR | 8 | 0–23 | Monatsbericht |
| RESTART_WEEKDAY / RESTART_HOUR | 0 / 3 | | Wochenneustart (0 = Sonntag, 7 = aus) |
| STRETCH_START_H / STRETCH_MAX | 12 / 8 | | Streckung bei langem Ausfall |
| MAIL_RETRY_MIN / MODEM_REGISTER_S | 5 / 60 | | Mail-Wiederholung / Registrierzeit |
| LOG_LEVEL | 3 | 0–3 | Umfang des Debug-Logs |
| DATA_RETENTION_DAYS / DEBUG_RETENTION_DAYS / LOG_LIMIT_MB | 3650 / 365 / 16000 | | Aufbewahrung |

## Grenzen

- **Großer Stromausfall:** Viele Mobilfunkmasten haben nur kurz Notstrom. Dann kommen keine SMS und Anrufe durch. Das Gerät misst weiter und schickt nach, sobald das Netz wieder da ist.
- **Prepaid-Gültigkeit:** Die Karte rechtzeitig aufladen (siehe [hardware.de.md](hardware.de.md)).
- **Akku:** etwa alle 3 Jahre tauschen.
- **Mail:** fest auf mailbox.org (SMTP 465, CA-Zertifikate bis 2031/2038 gültig). Für einen anderen Anbieter `mail.cpp` und `mailbox_ca.h` anpassen.
