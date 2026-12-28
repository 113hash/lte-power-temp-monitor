#include "settings.h"
#include <ArduinoJson.h>
#include <errno.h>
bool validSettings(const Settings &s) {
#define CHECK(n, d, l, h)                                                                                    \
  if (s.n < (l) || s.n > (h)) return false;
  SETTINGS_FIELDS(CHECK)
#undef CHECK
  return s.CRIT_BATT_PCT < s.LOW_BATT_PCT && s.AIR_TMIN1_X10 > s.AIR_TMIN2_X10 && s.AIR_TMIN2_X10 > s.AIR_TMIN3_X10 &&
         s.POWER_CALL_MIN > s.POWER_SMS_MIN &&
         (s.CHECK_SMS_EXTRA == 0 || (s.CHECK_SMS_EXTRA / 100 >= 1 && s.CHECK_SMS_EXTRA % 100 >= 1 &&
                                     s.CHECK_SMS_EXTRA % 100 <= 31));
}
String settingsJson(const Settings &s) {
  JsonDocument j;
  j["schema"] = 5;
#define WRITE(n, d, l, h) j[#n] = s.n;
  SETTINGS_FIELDS(WRITE)
#undef WRITE
  String out;
  serializeJsonPretty(j, out);
  return out;
}
bool parseSettings(const String &text, Settings &s, bool *migrated) {
  if (migrated) *migrated = false;
  if (text.length() > 8192) return false;
  JsonDocument j;
  if (deserializeJson(j, text) || !j.is<JsonObject>() || !j["schema"].is<int>()) return false;
  int schema = j["schema"].as<int>();
  if (schema < 1 || schema > 5) return false;
  Settings c{};
  unsigned keys = 1;
  // A key missing from an older settings file keeps its compiled default (so adding a setting in a new
  // firmware version does not invalidate the saved file); a present key must be a valid integer.
#define READ(n, d, l, h)                                                                                     \
  if (!j[#n].isNull()) {                                                                                     \
    if (!j[#n].is<int32_t>()) return false;                                                                  \
    c.n = j[#n].as<int32_t>();                                                                               \
    ++keys;                                                                                                  \
  }
  SETTINGS_FIELDS(READ)
#undef READ
  (void)keys; // unknown keys (e.g. DEBUG_MASK /1) are ignored and dropped on rewrite
  if (schema == 1) {
    // migration: old defaults that were never changed by hand move to the new defaults.
    if (c.SMS_POLL_BATTERY_S == 300) c.SMS_POLL_BATTERY_S = DEFAULT_SETTINGS.SMS_POLL_BATTERY_S;
    if (c.REMINDER_MASK == 1) c.REMINDER_MASK = DEFAULT_SETTINGS.REMINDER_MASK;
    if (c.DATA_RETENTION_DAYS == 90) c.DATA_RETENTION_DAYS = DEFAULT_SETTINGS.DATA_RETENTION_DAYS;
  }
  if (schema < 5) {
    // migration: the old storage defaults (2 years, 7 days, 100 MB) move to the new ones.
    if (c.DATA_RETENTION_DAYS == 730) c.DATA_RETENTION_DAYS = DEFAULT_SETTINGS.DATA_RETENTION_DAYS;
    if (c.DEBUG_RETENTION_DAYS == 7) c.DEBUG_RETENTION_DAYS = DEFAULT_SETTINGS.DEBUG_RETENTION_DAYS;
    if (c.LOG_LIMIT_MB == 100) c.LOG_LIMIT_MB = DEFAULT_SETTINGS.LOG_LIMIT_MB;
  }
  if (schema < 5 && migrated) *migrated = true; // rewrite the file with all current keys
  if (!validSettings(c)) return false;
  s = c;
  return true;
}
bool changeSetting(Settings &s, const String &key, const String &val) {
  if (!val.length() || val.length() > 10) return false;
  String input = val;
  if (key == "LOG_LEVEL") {
    if (val == "DEBUG")
      input = "3";
    else if (val == "INFO")
      input = "2";
    else if (val == "WARN")
      input = "1";
    else if (val == "ERROR")
      input = "0";
  }
  char *end;
  errno = 0;
  long v = strtol(input.c_str(), &end, 10);
  if (errno || *end || end == input.c_str() || v < INT32_MIN || v > INT32_MAX) return false;
  Settings c = s;
  bool found = false;
#define SET(n, d, l, h)                                                                                      \
  if (key == #n) {                                                                                           \
    c.n = v;                                                                                                 \
    found = true;                                                                                            \
  }
  SETTINGS_FIELDS(SET)
#undef SET
  if (!found || !validSettings(c)) return false;
  s = c;
  return true;
}
String getSetting(const Settings &s, const String &key) {
#define GET(n, d, l, h)                                                                                      \
  if (key == #n) return String(s.n);
  SETTINGS_FIELDS(GET)
#undef GET
  return "";
}
