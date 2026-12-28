#pragma once
#include <esp_task_wdt.h>
// Set by monitorSetup once the loop task is subscribed to the task watchdog.
extern bool wdtActive;
// Called inside long blocking operations (modem registration, Wi-Fi, NTP, SMTP, AT waits) so a
// single slow but progressing communication step cannot exhaust the 180 s watchdog on its own.
inline void feedWatchdog() {
  if (wdtActive) esp_task_wdt_reset();
}
