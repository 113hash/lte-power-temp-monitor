# Operation and logic

[Deutsch](bedienung.de.md)

All messages to users are in German (texts in `texte.h`); commands are German or English.

## Contacts

Up to 4 contacts in `config_users.h`, each with a level:

- **INFO** gets short, plain texts, e.g. for elderly relatives.
- **DEBUG** gets technical texts, full mails and the technical messages: startup mail, sensor fault, mail failure, Wi-Fi or mobile down for 12 h, self-test.

Only SMS and calls from these numbers are answered. Contacts changed by SMS (`USER`) are stored in NVS and then replace `config_users.h`.

## SMS commands

Case does not matter.

| Command | Effect |
|---|---|
| `STATUS` | status SMS: power, temperatures, battery |
| *call* | rejected, then a status SMS (at most every 2 min) |
| `STATUS MAIL` / `STATUS ALL` | full status by mail to yourself / to everyone |
| `STATUS SMS ALL` | short status SMS to all contacts |
| `STOP` | ends the running call round (alarm SMS continue) |
| `TEST STROM` / `TEST TEMP` | test alarm: test SMS and call round with announcement |
| `NETZ` (`NETWORK`) | operator and signal |
| `SPEICHER` (`STORAGE`) | SD card state |
| `GUTHABEN` | prepaid balance via USSD |
| `USER LIST` | list contacts |
| `USER 2 +4917612345678 name@mail.de INFO` | set contact 2 (or `DEBUG`). DEBUG contacts only |
| `USER 2 DEL` / `USER RESET` | delete contact / back to `config_users.h` |
| `GET SETTINGS` | all settings by mail |
| `GET NAME` / `SET NAME VALUE` | read / change one setting (stored on the SD card) |
| `VALIDATE` | check the settings |
| `REBOOT` / `RESET` | restart / restart with default settings |
| `RESET MODEM` | power-cycle the modem |
| `HELP` | command list |

The serial monitor (115200 baud) also accepts `SETTINGS`, `SENSOREN`, `WLAN`, `MODEM` and raw `AT…` commands.

## Alarm logic

**Power**

- Detected from header and battery voltage, every 200 ms on mains; outages from about 0.5 s are caught.
- After 10 min (`POWER_SMS_MIN`): SMS and mail to everyone. After 60 min (`POWER_CALL_MIN`): call round. Then a reminder every 120 min (`POWER_REMINDER_MIN`, at most `REMINDER_MAX_DAY` = 10 a day).
- Power stable for 10 s: all-clear. After short outages without SMS, the all-clear goes to DEBUG only.

**Temperature**

- Measured every 5 min; a level counts after 2 readings in a row (`CONFIRM_SAMPLES`), hysteresis 0.5 °C.
- Levels: below 13 °C notice, below 11 °C warning, below 8 °C alarm with calls (`AIR_TMIN1/2/3_X10`).
- `TEMP_ALARM_SENSORS` selects the alarming sensors (1 inside, 2 sensor 1, 4 sensor 2, sum); the lowest counts.
- If a non-alarming external probe reads 15 °C or more (`WATER_CALL_VETO_X10`), no calls are made (plausibility check).
- Reaching level 3 again after recovering to level 2 is a new alarm.

**Call round**

- Every contact in `CALL_MASK` is called twice in a row, ringing 25 s.
- When a call connects (person or voicemail), the announcement plays and the call ends.
- SMS are checked between calls so `STOP` takes effect immediately.
- If nobody answers, a final SMS goes to everyone.

**Delivery**

- Every warning goes by SMS and by mail. One delivered copy is enough: if the mail fails but the SMS arrived, nothing is resent.
- Mail failure triggers a fallback SMS; Wi-Fi or mobile down for 12 h triggers a notice on the other channel.

## Schedule

| What | When |
|---|---|
| Check SMS to everyone | 1st of November–March and 10 July, 10:00 |
| Check SMS to DEBUG only | 1st of April–October, 10:00 (keeps a prepaid SIM in use) |
| Monthly report by mail | 1st, 08:00 |
| Restart with modem self-test | Sundays 03:00, on mains and when idle |
| Balance query | weekly, on mains |
| SD card cleanup | daily, on mains |

## Power use

- **Mains:** modem always on, SMS checked every 10 s.
- **Outage, first 5 min:** stays awake (most outages are short), SMS every 10 s.
- **Then deep sleep:** power check every minute, measurement every 5 min, the modem is switched on every 15 min for the SMS check and is unpowered otherwise.
- **From 12 h:** the SMS check doubles after 12, 24 and 48 h up to 2 h; measurement and power check up to four times less often.
- About 11 mA average measured; runtime about 8–11 days, up to about 2 weeks with stretching.

## Storage (microSD)

```
/monitor/config/settings.json    settings (changed by SMS)
/monitor/data/YYYY/sample_*.csv  measurements (every 5 min)
/monitor/logs/YYYY/event_*.log   events
/monitor/logs/YYYY/debug_*.log   technical log
/monitor/monthly/                monthly statistics
```

Measurements are kept 10 years (`DATA_RETENTION_DAYS`), debug logs 1 year (`DEBUG_RETENTION_DAYS`), at most 16 GB (`LOG_LIMIT_MB`). State and contacts are also kept in NVS. Without an SD card the device keeps running but records nothing.

## Settings

All integers; temperatures in tenths of °C. Change with `SET NAME VALUE`. The full list with ranges is in `settings_default.h`; the German table in [bedienung.de.md](bedienung.de.md#einstellungen) lists every key with its default.

## Limits

- **Wide-area blackout:** many cell sites have only short backup power; SMS and calls may then fail. The device keeps measuring and sends once the network is back.
- **Prepaid validity:** top up the SIM in time (see [hardware.en.md](hardware.en.md)).
- **Battery:** replace about every 3 years.
- **Mail:** fixed to mailbox.org (SMTP 465, CA certificates valid until 2031/2038). For another provider adapt `mail.cpp` and `mailbox_ca.h`.
