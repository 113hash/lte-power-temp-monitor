# Changelog

## 1.0.0 – 2026-12-28

First public release. Developed and field-tested through internal versions on the Waveshare ESP32-S3-A7670E-4G V2.0.

- Mains power monitoring (header + battery voltage), 200 ms checks on mains, SMS/mail after 10 min, call round after 60 min, reminders, all-clear.
- Temperature monitoring (DHT22 inside, two DS18B20 probes), three levels with hysteresis and confirmation, calls at the lowest level, selectable alarm sensors, plausibility veto.
- Call rounds: every contact twice, announcement played into the call (English (Amy) and German (Thorsten) synthetic announcements included, own recordings via script), STOP by SMS between calls, incoming calls rejected, call from a known contact returns a status SMS.
- INFO/DEBUG contacts, contacts changeable by SMS (USER), settings changeable by SMS (GET/SET), German texts in texte.h.
- Battery operation with the modem unpowered between polls (~11 mA), stretched intervals in long outages, measured battery curve for the VTC6 cell.
- Self-monitoring: weekly restart with modem self-test, modem power-cycle on failure, check SMS, monthly report, prepaid balance via USSD, Wi-Fi/mobile 12 h notices, watchdog.
- Time from the mobile network (NTP as fallback), mail via mailbox.org (TLS), data logging on microSD (10 years, year folders).
