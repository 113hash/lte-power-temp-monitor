#pragma once
#include <Arduino.h>
#include <time.h>
struct Inbound {
  int index = -1;
  String sender, body;
};
void modemInit();
void modemOff();
void modemKeep(); // keep the modem powered through deep sleep
bool modemRegister(unsigned seconds);
bool modemRegistered();
bool sendSMS(const char *, const String &);
bool readSMS(Inbound &);
bool deleteSMS(int);
// Nonblocking call state serviced by main scheduler.
bool dial(const char *);
String modemDialError();
String modemUssd(const char *code); // // modem reply of the last failed dial
int callStatus(); // 0 connected, 1 still dialing, 2 ended/failed
void hangup();
void modemDropIfChanged(const char *path, size_t len);
String modemRejectIncoming();
bool modemStoreFile(const char *path, const uint8_t *data, size_t len); // copy once to modem C:/
bool modemPlayRemote(const char *path);                                  // play into the connected call
void modemStopPlay();
String modemSignal();
bool modemNetworkTime(time_t &utc); // network (NITZ) time in UTC, only if plausible
// Bench diagnostics (serial only): why the last registration failed, a summary of SIM/network
// state, and a raw AT command. Never reachable by SMS.
String modemLastError();
bool modemResponsive(); // false if the last registration attempt got no AT answer at all
String modemDiagnose();
String modemRaw(const String &command);
