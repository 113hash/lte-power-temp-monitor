#pragma once
#include <Arduino.h>
bool wifiConnect(unsigned limitMs = 20000);
void wifiStop();
bool syncTime();
String localStamp(time_t t = 0);
// Sent: accepted by SMTP. NoWifi: no Wi-Fi association (caller may defer). Failed: anything else.
enum class MailResult : uint8_t { Sent, NoWifi, Failed };
String mailLastError(); // reason of the last failed sendMail, empty after success
String wifiTest();      // serial WLAN command: connect, NTP, report
MailResult sendMail(const char *address, const String &subject, const String &body);
