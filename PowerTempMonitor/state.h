#pragma once
#include <Arduino.h>
#include "sensors.h"
#include "settings_default.h"
constexpr uint32_t STATE_MAGIC = 0x1000000D; // prepaid balance
struct Extreme {
  int16_t low = NA_TEMP, high = NA_TEMP;
  int64_t lowTime = 0, highTime = 0;
  uint32_t count = 0;
};
struct Month {
  uint32_t id = 0;
  uint32_t samples = 0;
  Extreme v[4];
  uint8_t pending = 0;
};
enum SmsBits : uint32_t {
  SMS_POWER = 1,
  SMS_POWER_CRIT = 2,
  SMS_REMINDER = 4,
  SMS_RESTORED = 8,
  SMS_TEMP = 16,
  SMS_TEMP_CRIT = 32,
  SMS_TEMP_OK = 64,
  SMS_MAIL_FAIL = 128,
  SMS_NO_ANSWER = 256,
  SMS_NET_BACK = 512,
  SMS_BATT_LOW = 1024,
  SMS_BATT_CRIT = 2048,
  SMS_STATUS = 4096,   // plain status SMS (STATUS SMS ALL)
  SMS_WIFI_DOWN = 8192, // Wi-Fi down for CHANNEL_ALERT_H hours (on mains)
  SMS_WIFI_OK = 16384,  // Wi-Fi back after such a notice
  SMS_CHECK = 32768,    // scheduled check SMS
  SMS_TEST_POWER = 65536, // TEST STROM
  SMS_TEST_TEMP = 131072  // TEST TEMP
};
enum MailBits : uint16_t {
  MAIL_BOOT = 1,
  MAIL_POWER_OK = 2,
  MAIL_TEMP = 4,
  MAIL_TEMP_OK = 8,
  MAIL_STATUS = 16,
  MAIL_SETTINGS = 32,
  MAIL_FAULT = 64,
  MAIL_BATT = 128,
  MAIL_POWER = 256,       // power outage (Wi-Fi still up at the first alarm step)
  MAIL_ALARM = 512,       // alarm SMS could not be sent (mobile network down) -> by mail
  MAIL_MOBILE_DOWN = 1024, // mobile network down for CHANNEL_ALERT_H hours
  MAIL_MOBILE_OK = 2048,  // mobile network back after such a notice
  MAIL_SELFTEST = 4096    // modem self-test after the weekly restart failed
};
// SMS bits that are warnings and get a mail fallback when the mobile network is down.
constexpr uint32_t SMS_ALARM_BITS = 1 | 2 | 4 | 8 | 16 | 32 | 64 | 256 | 1024 | 2048;
struct State {
  uint32_t magic = STATE_MAGIC, revision = 0;
  uint64_t serial = 0, now = 0;
  int64_t epoch = 0;
  uint32_t sleep = 0;
  uint64_t nextSample = 0, nextPower = 0, nextPoll = 0, nextMobile = 0, nextCall = 0, nextReminder = 0,
           outageStart = 0, lastOutage = 0, lastSample = 0, nextSmsTry = 0, nextRotate = 0, nextMount = 0,
           budgetStart = 0, nextWifiCheck = 0, healthySince = 0, nextSync = 0;
  uint8_t wifiProbe = 0, supply = 0, powerLevel = 0, tempLevel = 0, tempHighest = 0, tempCandidate = 0,
          tempCount = 0, callCauses = 0, callAttempts = 0, callDoneCauses = 0;
  bool recoveryMode = false;
  uint8_t bootFailures = 0;
  bool outage = false, unknownOutage = false, mobileOffline = false, resetIntent = false;
  uint8_t mobileFailures = 0, backoff = 0, mailFail[4] = {}, fallback[4] = {};
  uint32_t sms[4] = {}, smsTried[4] = {};
  uint16_t mail[4] = {};
  uint64_t mailDue[4] = {};
  uint64_t sampleCount = 0, bootCount = 0, sdErrors = 0, nvsErrors = 0;
  uint32_t sensorFault = 0, monthDropped = 0, lastMonth = 0;
  uint16_t smsBudget = 0;
  bool activeValid = false;
  Settings active{};
  Reading reading{};
  Month month{}, deferred[2]{};
  // sensor-fault mail debounce (air/RH/water bits only; gauge bit excluded) and NVS write pacing.
  uint32_t faultCandidate = 0, faultReported = 0;
  uint8_t faultCount = 0;
  // low-battery warning level reached in this outage (0 none, 1 low, 2 critical) and confirmations.
  uint8_t battWarn = 0, battLowCount = 0;
  uint8_t callAnswered = 0; // some call of the current sequence connected (person or voicemail)
  uint64_t lastNvs = 0;

  uint32_t smsSent[4] = {};             // warning SMS delivered for the current event
  uint32_t smsMailed[4] = {};           // alarm SMS bits already sent by mail (mobile down)
  uint64_t reminderWindow = 0;          // start of the 24 h reminder window
  uint8_t reminderCount = 0;            // reminder SMS rounds in that window
  uint64_t wifiDownSince = 0, mobileDownSince = 0, nextWifiProbe = 0;
  bool wifiNotified = false, mobileNotified = false;
  uint32_t lastCheckSms = 0, lastWeeklyRestart = 0; // local date YYYYMMDD
  bool plannedRestart = false, selfTestPending = false;
  char balance[72] = {};   // last prepaid balance answer (USSD)
  int64_t balanceTime = 0; // epoch of that answer
  uint32_t crc = 0;
};
extern State st;
extern bool sdOK, nvsOK;
bool storageMount();
void storageClose();
void storageInitNVS();
bool restoreState(bool deep);
bool persist(bool critical = false);
bool setResetIntent(bool);
bool getResetIntent();
bool loadBlob(const char *key, void *out, size_t n);
bool saveBlob(const char *key, const void *in, size_t n);
bool eraseBlob(const char *key);
void retainRTC(uint32_t sleep);
bool readText(const char *, String &, size_t limit = 8192);
bool replaceText(const char *, const String &);
void logLine(const String &, bool debug = false);
void logReading(const Reading &, const String &);
void rotateLogs(unsigned mb, unsigned days, unsigned debugDays);
bool saveMonth(const Month &);
bool findMonth(unsigned user, Month &);
bool markMonth(Month &, unsigned user);
