#pragma once
#include <Arduino.h>
#include <time.h>
// Time sources, in priority order: 1. NTP (Wi-Fi), 2. mobile network time (NITZ via the modem),
// 3. the ESP32's own clock, which keeps running through deep sleep. A new time is accepted only if it
// is plausible: not before this firmware was built and not more than 30 years after.
time_t buildEpoch();
bool plausibleTime(time_t t);
time_t utcFromCivil(int year, int month, int day, int hour, int minute, int second);
void noteTimeSync(const char *source); // records source and moment of a successful sync
const char *timeSource();              // "NTP", "Mobilfunk" or "keine"
time_t lastTimeSync();                 // wall-clock time of the last sync, 0 if none
bool setSystemTime(time_t utc);
