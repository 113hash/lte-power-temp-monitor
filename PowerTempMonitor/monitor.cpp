#include <esp_heap_caps.h>
#include "monitor.h"
#include "alarm_logic.h"
#include "state.h"
#include "settings.h"
#include "config_users.h"
#include "config_hardware.h"
#include "modem.h"
#include "mail.h"
#include "watchdog.h"
#include "texte.h"
#include "timekeeping.h"
#include "audio_data.h"
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_task_wdt.h>
#include <esp_idf_version.h>
#include <time.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
bool wdtActive = false;
static Settings cfg{}, saved{};
static const char *SETTINGS_PATH = "/monitor/config/settings.json";
static uint64_t base = 0;
static int64_t bootUs = 0;
static bool modemOn = false, calling = false, callConnected = false, wifiKnownDown = false,
            unknownBoot = false, configOK = false,
            settingsMigrated = false;
static uint64_t callEnd = 0, nextCallPoll = 0, restoreSince = 0, lastReadCommand[4] = {};
static Supply candidate = Supply::Unknown;
static unsigned candidateCount = 0;
static String serialLine;
static uint8_t callInProgressCauses = 0;
static bool fastRecheck = false;          // confirm a power change 200 ms later
static uint32_t fastRecheckAt = 0, lastFastMs = 0;
static String selfTestReport;
static bool testOverride = false;
static int16_t testAir = 0, testW1 = 0, testW5 = 0;
static uint64_t now() {
  return base + (uint64_t)((esp_timer_get_time() - bootUs) / 1000000);
}
// Sensor-fault bits: 1 air, 2 humidity, 4 water 1 m, 8 water 5 m, 16 battery gauge (diagnostic only).
static constexpr uint32_t FAULT_MAIL_BITS = 15;     // the gauge bit never triggers mail
static constexpr uint8_t FAULT_CONFIRM_SAMPLES = 3; // scheduled samples in a row (about 15 min)
static constexpr uint32_t ROUTER_BOOT_WAIT_S = 300;   // first mail after power restoration
static constexpr uint32_t STARTUP_MAIL_DELAY_S = 60; // first mail after a (non-deep-sleep) boot
static constexpr uint32_t WIFI_GRACE_S = 600;        // no Wi-Fi in the first 10 min on mains: retry, no failure
static String faultText(uint32_t mask) {
  if (!mask) return TXT_MAIL_KEINE;
  static const char *names[] = {TXT_LUFT, TXT_FEUCHTE, TXT_EXT1, TXT_EXT2, TXT_AKKUMESSUNG};
  String t;
  for (unsigned b = 0; b < 5; ++b)
    if (mask & (1u << b)) t += (t.length() ? ", " : "") + String(names[b]);
  return t;
}
static void tick() {
  st.now = now();
  st.epoch = time(nullptr);
}
static bool commit(bool critical = false) { // critical: also write the NVS backup now
  tick();
  return persist(critical);
}
static void log(const String &s, bool debug = false) {
  if (!debug || cfg.LOG_LEVEL >= 3) logLine(s, debug);
}
static bool phoneValid(const String &s) {
  if (s.length() < 8 || s.length() > 16 || s[0] != '+') return false;
  for (unsigned i = 1; i < s.length(); ++i)
    if (s[i] < '0' || s[i] > '9') return false;
  return true;
}
// active contacts: config_users.h, unless changed by SMS (USER command, stored in NVS).
struct Contact {
  char phone[17];
  char email[64];
  uint8_t level;
};
struct ContactBlob {
  uint32_t magic;
  Contact c[4];
};
static constexpr uint32_t CONTACT_MAGIC = 0x55534531; // "USE1"
static Contact users[4];
static bool usersFromSms = false;
static void loadUsers() {
  ContactBlob b{};
  if (loadBlob("users", &b, sizeof b) && b.magic == CONTACT_MAGIC) {
    memcpy(users, b.c, sizeof users);
    for (auto &u : users) {
      u.phone[16] = 0;
      u.email[63] = 0;
    }
    usersFromSms = true;
    return;
  }
  for (unsigned i = 0; i < 4; ++i) {
    snprintf(users[i].phone, sizeof users[i].phone, "%s", USERS[i].phone);
    snprintf(users[i].email, sizeof users[i].email, "%s", USERS[i].email);
    users[i].level = USERS[i].level;
  }
  usersFromSms = false;
}
static bool saveUsers() {
  ContactBlob b{};
  b.magic = CONTACT_MAGIC;
  memcpy(b.c, users, sizeof users);
  return saveBlob("users", &b, sizeof b);
}
static bool enabled(unsigned i) {
  if (i >= 4 || !phoneValid(users[i].phone) || !strchr(users[i].email, '@')) return false;
  for (unsigned j = 0; j < 4; ++j)
    if (j != i && !strcmp(users[i].phone, users[j].phone)) return false;
  return true;
}
static uint8_t enabledMask() {
  uint8_t b = 0;
  for (unsigned i = 0; i < 4; ++i)
    if (enabled(i)) b |= 1 << i;
  return b;
}
// DEBUG contacts get technical texts and messages; INFO contacts short, plain texts and
// only what matters to them. INFO is the default (config_users.h); without a DEBUG contact the
// technical messages (startup, sensor fault, self-test, ...) are only logged.
static bool isDebug(unsigned i) { // level per contact in config_users.h
  return i < 4 && users[i].level == DEBUG;
}
constexpr uint32_t SMS_DEBUG_ONLY = SMS_MAIL_FAIL | SMS_WIFI_DOWN | SMS_WIFI_OK | SMS_NET_BACK;
constexpr uint16_t MAIL_DEBUG_ONLY = MAIL_BOOT | MAIL_FAULT | MAIL_MOBILE_DOWN | MAIL_MOBILE_OK | MAIL_SELFTEST;
static void smsQueue(uint8_t mask, uint32_t bits) {
  for (unsigned i = 0; i < 4; ++i)
    if ((mask & (1 << i)) && enabled(i)) {
      uint32_t b = isDebug(i) ? bits : bits & ~SMS_DEBUG_ONLY;
      if (!b) continue;
      st.smsTried[i] &= ~(b & ~st.sms[i]);
      st.sms[i] |= b;
    }
}
// a warning goes by SMS and mail, but one delivered copy is enough. These pairs say which
// SMS covers which mail. A mail that cannot go out now is dropped once its SMS was delivered (no mail
// flood when Wi-Fi returns), and an SMS still waiting for the mobile network is dropped once the mail
// was delivered.
static const struct {
  uint16_t mail;
  uint32_t sms;
} PAIRS[] = {{MAIL_POWER, SMS_POWER | SMS_POWER_CRIT},
             {MAIL_TEMP, SMS_TEMP | SMS_TEMP_CRIT},
             {MAIL_BATT, SMS_BATT_LOW | SMS_BATT_CRIT},
             {MAIL_POWER_OK, SMS_RESTORED},
             {MAIL_TEMP_OK, SMS_TEMP_OK}};
static void mailQueue(uint8_t mask, uint16_t bits0) {
  for (unsigned i = 0; i < 4; ++i)
    if ((mask & (1 << i)) && enabled(i)) {
      uint16_t bits = isDebug(i) ? bits0 : bits0 & ~MAIL_DEBUG_ONLY;
      if (!bits) continue;
      if (!st.mail[i]) st.mailDue[i] = now();
      st.mail[i] |= bits;
      for (auto &p : PAIRS)
        if (bits & p.mail) st.smsSent[i] &= ~p.sms; // new event: nothing delivered yet
    }
}
// Drop queued warning mails whose SMS reached contact i. Returns the mail bits that are left.
static uint16_t dropDeliveredMail(unsigned i) {
  for (auto &p : PAIRS)
    if ((st.mail[i] & p.mail) && (st.smsSent[i] & p.sms)) {
      st.mail[i] &= ~p.mail;
      log("E-Mail Kontakt " + String(i + 1) + " entfaellt (SMS bereits zugestellt)");
    }
  return st.mail[i];
}
static const char *powerText(bool kurz = false) {
  if (st.supply == 1) return kurz ? TXT_STROM_EIN_KURZ : TXT_STROM_EIN;
  if (st.supply == 2) return kurz ? TXT_STROM_AUS_KURZ : TXT_STROM_AUS;
  return kurz ? TXT_STROM_UNBEKANNT_KURZ : TXT_STROM_UNBEKANNT;
}
// Number with decimal comma, or the "not reachable" text (without unit) for a missing reading.
static String val(int16_t v, const char *na = TXT_NICHT_ERREICHBAR) {
  if (v == NA_TEMP) return na;
  String s(v / 100.0f, 1);
  s.replace(".", ",");
  return s;
}
static String valUnit(int16_t v, const char *unit, const char *na = TXT_NICHT_ERREICHBAR) {
  return v == NA_TEMP ? String(na) : val(v) + unit;
}
// German transliteration and GSM-7-safe ASCII for texts edited in texte.h (SMS and mail).
static String asciiDe(String t) {
  t.replace("\xC3\xA4", "ae");
  t.replace("\xC3\xB6", "oe");
  t.replace("\xC3\xBC", "ue");
  t.replace("\xC3\x84", "Ae");
  t.replace("\xC3\x96", "Oe");
  t.replace("\xC3\x9C", "Ue");
  t.replace("\xC3\x9F", "ss");
  t.replace("\xC2\xB0", "");
  String out;
  for (unsigned k = 0; k < t.length(); ++k) {
    unsigned char c = t[k];
    if (c >= 128 || c == 26 || c == '`' || c == '{' || c == '}' || c == '[' || c == ']' || c == '\\' ||
        c == '^' || c == '~' || c == '|')
      continue;
    out += (char)c;
  }
  return out;
}
// Charge level in percent, interpolated from BATT_CURVE (config_hardware.h); -1 if no valid reading.
static int battPct() {
  if (!(st.reading.flags & 1)) return -1;
  int mv = st.reading.gaugeMv;
  const unsigned n = sizeof BATT_CURVE / sizeof BATT_CURVE[0];
  if (mv >= BATT_CURVE[0][0]) return 100;
  for (unsigned k = 1; k < n; ++k)
    if (mv >= BATT_CURVE[k][0]) {
      int v1 = BATT_CURVE[k - 1][0], p1 = BATT_CURVE[k - 1][1], v0 = BATT_CURVE[k][0], p0 = BATT_CURVE[k][1];
      return p0 + (mv - v0) * (p1 - p0) / (v1 - v0);
    }
  return 0;
}
// interval factor in a long outage on battery: 1, then x2 after STRETCH_START_H hours, x4 after twice
// that, ... up to STRETCH_MAX (defaults: 12 h x2, 24 h x4, 48 h x8). At or below LOW_BATT_PCT: STRETCH_MAX.
// Applies to the SMS poll (modem start); sampling and the power check use at most x4.
static unsigned stretch() {
  if (!st.outage || st.supply != 2) return 1;
  uint64_t age = now() - st.outageStart, t = cfg.STRETCH_START_H * 3600ULL;
  unsigned f = 1;
  while (f < (unsigned)cfg.STRETCH_MAX && age >= t) {
    f = min(f * 2, (unsigned)cfg.STRETCH_MAX);
    t *= 2;
  }
  int p = battPct();
  if (p >= 0 && p <= cfg.LOW_BATT_PCT) f = cfg.STRETCH_MAX;
  return f;
}
static unsigned stretchSmall() {
  return min(stretch(), 4u);
}
static unsigned batteryCheckS() {
  return cfg.POWER_CHECK_BATTERY_S * stretchSmall();
}
static String battSms(bool mv = false) { // " Akku 78%" always, DEBUG long form with volts
  int p = battPct();
  String t = String(" ") + TXT_AKKU + " " + (p < 0 ? String("?") : String(p) + "%");
  if (mv && p >= 0) {
    String v(st.reading.gaugeMv / 1000.0f, 2);
    v.replace(".", ",");
    t += " (" + v + "V)";
  }
  return t;
}
static String battMail() {
  int p = battPct();
  if (p < 0) return String(TXT_AKKU) + ": " + TXT_NICHT_ERREICHBAR;
  String v(st.reading.gaugeMv / 1000.0f, 2);
  v.replace(".", ",");
  return String(TXT_AKKU) + ": " + String(p) + " % (" + v + " V, " +
         (st.supply == 1 ? TXT_AKKU_LAEDT : TXT_AKKU_HINWEIS) + ")";
}
static String shortTime() {
  time_t t = time(nullptr);
  if (t < 1767225600) return TXT_ZEIT_UNBEKANNT;
  struct tm tm {};
  localtime_r(&t, &tm);
  char b[32];
  strftime(b, sizeof b, "%d.%m.%y %H:%M", &tm);
  return String(b) + (tm.tm_isdst > 0 ? " MESZ" : " MEZ");
}
// SMS text, built from texte.h. Tries LANG, then KURZ, then MINI, then a flags-only form, and uses
// the first that fits into one 160-character SMS.
static String infoSMS(uint32_t bits);
static String statusSMS(uint32_t bits = 0, bool info = false) {
  if (info) return infoSMS(bits);
  bool power = bits & (SMS_POWER | SMS_POWER_CRIT | SMS_REMINDER);
  auto headline = [&](bool kurz) -> String {
    if (bits & SMS_NO_ANSWER) return kurz ? TXT_KEIN_KONTAKT_KURZ : TXT_KEIN_KONTAKT;
    if (bits & (SMS_POWER_CRIT | SMS_TEMP_CRIT)) return kurz ? TXT_KRITISCH_KURZ : TXT_KRITISCH;
    if (bits & SMS_BATT_CRIT) return kurz ? TXT_AKKU_KRITISCH_KURZ : TXT_AKKU_KRITISCH;
    if (bits & SMS_POWER) return kurz ? TXT_ALARM_STROM_KURZ : TXT_ALARM_STROM;
    if (bits & SMS_TEMP) return kurz ? TXT_ALARM_TEMP_KURZ : TXT_ALARM_TEMP;
    if (bits & SMS_BATT_LOW) return kurz ? TXT_AKKU_SCHWACH_KURZ : TXT_AKKU_SCHWACH;
    if (bits & SMS_RESTORED) return kurz ? TXT_ENTWARNUNG_STROM_KURZ : TXT_ENTWARNUNG_STROM;
    if (bits & SMS_TEMP_OK) return kurz ? TXT_ENTWARNUNG_TEMP_KURZ : TXT_ENTWARNUNG_TEMP;
    if (bits & SMS_REMINDER) return kurz ? TXT_ERINNERUNG_STROM_KURZ : TXT_ERINNERUNG_STROM;
    if (bits & SMS_WIFI_DOWN) {
      uint64_t h = st.wifiDownSince ? (now() - st.wifiDownSince) / 3600 : (uint64_t)cfg.CHANNEL_ALERT_H;
      return String(kurz ? TXT_WLAN_GESTOERT_KURZ : TXT_WLAN_GESTOERT) + " " + String((unsigned long)h) + " h";
    }
    if (bits & SMS_WIFI_OK) return kurz ? TXT_WLAN_WIEDER_KURZ : TXT_WLAN_WIEDER;
    if (bits & SMS_CHECK) return kurz ? TXT_KONTROLL_SMS_KURZ : TXT_KONTROLL_SMS;
    if (bits & SMS_TEST_POWER) return kurz ? TXT_TEST_STROM_KURZ : TXT_TEST_STROM;
    if (bits & SMS_TEST_TEMP) return kurz ? TXT_TEST_TEMP_KURZ : TXT_TEST_TEMP;
    if (st.tempLevel >= 2) return TXT_STATUS_ALARM;
    if (st.supply != 1 || st.tempLevel || (st.sensorFault & FAULT_MAIL_BITS)) return TXT_STATUS_WARNUNG;
    return TXT_STATUS_OK;
  };
  auto extras = [&](bool kurz, const char *sep) -> String {
    String e;
    if (bits & SMS_NET_BACK) e += String(kurz ? TXT_MOBILFUNK_WIEDER_KURZ : TXT_MOBILFUNK_WIEDER) + sep;
    if (bits & SMS_MAIL_FAIL) e += String(kurz ? TXT_MAIL_FEHLER_KURZ : TXT_MAIL_FEHLER) + sep;
    if (power) {
      e += String(st.wifiProbe == 2 ? TXT_WLAN_AUS : st.wifiProbe == 1 ? TXT_WLAN_OK : TXT_WLAN_UNBEKANNT) + sep;
      e += String(TXT_AUSFALL) + " " + String((unsigned long)((now() - st.outageStart) / 60)) + " " +
           TXT_MINUTEN + sep;
    }
    return e;
  };
  auto &r = st.reading;
  const String head = String(TXT_GERAET) + " ";
  // LANG
  String body = shortTime() + "\n" + powerText() + battSms(true) + "\n" + TXT_SMS_LUFT + " " + valUnit(r.dhtC, " C") + " / " +
                valUnit(r.humidity, "% rF") + "\n" + TXT_SMS_S1 + " " + valUnit(r.shortC, " C") + " / " + TXT_SMS_S2 + " " +
                valUnit(r.longC, " C");
  String out = asciiDe(head + headline(false) + "\n" + extras(false, "\n") + body);
  if (out.length() <= 160) return out;
  // KURZ
  body = shortTime() + "\n" + powerText(true) + battSms() + "\n" + TXT_SMS_LUFT + " " +
         valUnit(r.dhtC, "C", TXT_NICHT_ERREICHBAR_KURZ) + " " + valUnit(r.humidity, "%", TXT_NICHT_ERREICHBAR_KURZ) +
         "\n" + TXT_SMS_S1 + " " + valUnit(r.shortC, "C", TXT_NICHT_ERREICHBAR_KURZ) + " " + TXT_SMS_S2 + " " +
         valUnit(r.longC, "C", TXT_NICHT_ERREICHBAR_KURZ);
  out = asciiDe(head + headline(true) + "\n" + extras(true, "\n") + body);
  if (out.length() <= 160) return out;
  // MINI
  body = shortTime() + " " + powerText(true) + battSms() + " " + TXT_SMS_LUFT_MINI + " " +
         valUnit(r.dhtC, "C", TXT_NICHT_ERREICHBAR_KURZ) + " " + valUnit(r.humidity, "%", TXT_NICHT_ERREICHBAR_KURZ) +
         " " + TXT_SMS_S1 + " " + valUnit(r.shortC, "C", TXT_NICHT_ERREICHBAR_KURZ) + " " + TXT_SMS_S2 + " " +
         valUnit(r.longC, "C", TXT_NICHT_ERREICHBAR_KURZ);
  out = asciiDe(head + headline(true) + "\n" + extras(true, ";") + "\n" + body);
  if (out.length() <= 160) return out;
  // Flags only (texts in texte.h too long): never exceed one SMS.
  out = asciiDe(head + headline(true) + "\n" + extras(true, ";"));
  return out.substring(0, 160);
}
// ---- INFO texts (plain, short) ----
static String clockOf(uint64_t mono) { // local "HH:MM" of a monotonic time stamp, "" if the clock is unknown
  time_t t = time(nullptr);
  if (!plausibleTime(t)) return "";
  t -= (time_t)(now() - mono);
  struct tm tm {};
  localtime_r(&t, &tm);
  char b[8];
  strftime(b, sizeof b, "%H:%M", &tm);
  return b;
}
static String sinceText(uint64_t mono) {
  String h = clockOf(mono);
  return h.length() ? String(" ") + TXT_I_SEIT + " " + h + " " + TXT_I_UHR : String("");
}
static String durationText(uint64_t secs) {
  if (secs < 5400) return String((unsigned long)((secs + 30) / 60)) + " " + TXT_I_MINUTEN;
  return String((unsigned long)((secs + 1800) / 3600)) + " " + TXT_I_STUNDEN;
}
static String gradText(int16_t v) {
  return v == NA_TEMP ? String(TXT_I_GESTOERT) : val(v) + " " + TXT_I_GRAD;
}
static String infoHeadline(uint32_t bits) {
  if (bits & SMS_NO_ANSWER) return TXT_I_KEIN_KONTAKT;
  if (bits & SMS_TEST_POWER) return TXT_TEST_STROM;
  if (bits & SMS_TEST_TEMP) return TXT_TEST_TEMP;
  if (bits & SMS_TEMP_CRIT) return TXT_I_SEHR_KALT;
  if (bits & (SMS_POWER_CRIT | SMS_REMINDER))
    return String(TXT_I_STROM_DAUER) + sinceText(st.outageStart) + " (" + durationText(now() - st.outageStart) + ")";
  if (bits & SMS_BATT_CRIT) return TXT_I_AKKU_LEER;
  if (bits & SMS_POWER) return String(TXT_I_STROM) + sinceText(st.outageStart);
  if (bits & SMS_TEMP) return TXT_I_KALT;
  if (bits & SMS_BATT_LOW) return TXT_I_AKKU_SCHWACH;
  if (bits & SMS_RESTORED) {
    String h = clockOf(now());
    return String(TXT_I_STROM_WIEDER) + (h.length() ? " (" + h + " " + TXT_I_UHR + ")" : String("")) + ". " +
           TXT_I_DAUERTE + " " + durationText(st.lastOutage) + ".";
  }
  if (bits & SMS_TEMP_OK) return TXT_I_TEMP_OK;
  String state = st.outage          ? String(TXT_I_STROM) + sinceText(st.outageStart)
                 : st.tempLevel >= 3 ? String(TXT_I_SEHR_KALT)
                 : st.tempLevel == 2 ? String(TXT_I_KALT)
                 : st.tempLevel == 1 ? String(TXT_I_KUEHL)
                                     : String(TXT_I_ALLES_OK);
  return (bits & SMS_CHECK) ? String(TXT_KONTROLL_SMS) + ": " + state : state;
}
static String infoSMS(uint32_t bits) {
  auto &r = st.reading;
  int p = battPct();
  String head = String(TXT_GERAET) + ": " + infoHeadline(bits) + "\n";
  String akku = String(TXT_AKKU) + " " + (p < 0 ? String("?") : String(p) + " %");
  String out = asciiDe(head + TXT_LUFT + " " + gradText(r.dhtC) + "\n" + TXT_EXT1 + " " + gradText(r.shortC) + "\n" +
                       TXT_EXT2 + " " + gradText(r.longC) + "\n" + akku);
  if (out.length() <= 160) return out;
  int16_t low = NA_TEMP;
  for (int16_t v : {r.dhtC, r.shortC, r.longC})
    if (v != NA_TEMP && (low == NA_TEMP || v < low)) low = v;
  out = asciiDe(head + TXT_I_TIEFSTE + " " + gradText(low) + "\n" + akku);
  return out.substring(0, 160);
}
static String detail() {
  auto &r = st.reading;
  String b = String(TXT_MAIL_TITEL) + " V1.0.0\nMesszeit: ";
  b += st.lastSample ? String((unsigned long long)(now() - st.lastSample)) + " s vor Bericht (monoton)"
                     : String(TXT_ZEIT_UNBEKANNT);
  b += "\n" + String(powerText());
  b += "\n" + String(TXT_LUFT) + ": " + valUnit(r.dhtC, " C") + "\n" + TXT_FEUCHTE + ": " +
       valUnit(r.humidity, " %") + "\n" + TXT_EXT1 + ": " + valUnit(r.shortC, " C") + "\n" + TXT_EXT2 + ": " +
       valUnit(r.longC, " C") + "\n" + battMail() + "\n5V-Schiene: " + String(r.headerMv) + " mV\nSD: " + String(sdOK ? "OK" : "Fehler") + "\nNVS: " + String(nvsOK ? "OK" : "Fehler") +
       "\nFirmware: V1.0.0\nMessungen: " + String((unsigned long long)st.sampleCount) + "\n";
  if (st.outage)
    b += String(TXT_MAIL_STROMAUSFALL_SEIT) + " " + String((unsigned long long)((now() - st.outageStart) / 60)) +
         " " + TXT_MINUTEN + "\n";
  if (st.unknownOutage) b += String(TXT_MAIL_DAUER_UNBEKANNT) + "\n";
  b += "SMS-Versuche (24h): " + String(st.smsBudget) + "/100\n";
  if (st.balanceTime)
    b += "Guthaben: " + String(st.balance) + " (Stand " + localStamp(st.balanceTime) + ")\n";
  b += "Mobilfunk: " + String(st.mobileOffline ? "gestoert" : "OK");
  if (st.mobileOffline && st.mobileDownSince)
    b += " seit " + String((unsigned long)((now() - st.mobileDownSince) / 60)) + " " + TXT_MINUTEN;
  b += "\nWLAN: " + (st.wifiDownSince ? "gestoert seit " + String((unsigned long)((now() - st.wifiDownSince) / 60)) +
                                             " " + TXT_MINUTEN
                                       : String("OK")) + "\n";
  if (st.recoveryMode) b += String(TXT_MAIL_WIEDERHERSTELLUNG) + "\n";
  if (st.sensorFault) b += String(TXT_MAIL_SENSORFEHLER) + " " + faultText(st.sensorFault) + "\n";
  return b;
}
static bool loadSettings() {
  String t;
  Settings a{};
  if (st.resetIntent) {
    cfg = saved = DEFAULT_SETTINGS;
    configOK = replaceText(SETTINGS_PATH, settingsJson(cfg));
    if (configOK && setResetIntent(false)) {
      st.resetIntent = false;
      commit(true);
    }
    return configOK;
  }
  bool migrated = false;
  if (readText(SETTINGS_PATH, t) && parseSettings(t, a, &migrated)) {
    cfg = saved = a;
    configOK = true;
    if (migrated) { // schema 1/2 -> 3 with the new settings (schema 1: updated old defaults)
      configOK = replaceText(SETTINGS_PATH, settingsJson(a));
      settingsMigrated = true;
    }
    return true;
  }
  String backup = String(SETTINGS_PATH) + ".old";
  if (readText(backup.c_str(), t) && parseSettings(t, a)) {
    cfg = saved = a;
    configOK = replaceText(SETTINGS_PATH, settingsJson(a));
    return configOK;
  }
  cfg = saved = DEFAULT_SETTINGS;
  configOK = replaceText(SETTINGS_PATH, settingsJson(cfg));
  return configOK;
}
// mobile network time is the primary source (reliable here), at most hourly. NTP (Wi-Fi) is only
// a fallback when no mobile time has been set for 24 h or the clock is not valid.
static void syncFromModem() {
  time_t now_ = time(nullptr), t;
  bool clockOk = plausibleTime(now_);
  if (clockOk && now_ - lastTimeSync() < 3600) return;
  if (!modemNetworkTime(t)) return;
  if (setSystemTime(t)) {
    noteTimeSync("Mobilfunk");
    if (!clockOk) log("Uhrzeit vom Mobilfunknetz gesetzt: " + localStamp());
  }
}
static void mobileBackoff() {
  hangup();
  calling = false;
  // On battery the modem is switched off between attempts to save power. On mains it stays on (no
  // repeated power-up cycles), unless it did not answer at all; then a power cycle may help.
  // the modem supply is cut (GPIO21); on mains it is switched on again at the next attempt.
  // always a full power cycle, also on mains: the modem can answer "AT" but hang otherwise
  // (SIM no answer after a USSD menu) and then only recovers without supply. On mains retry every 5 min.
  modemOff();
  modemOn = false;
  if (!st.mobileOffline) st.mobileDownSince = now();
  st.mobileOffline = true;
  unsigned wait = st.supply == 1 ? logic::retryDelay(0) : logic::retryDelay(st.backoff);
  st.nextMobile = now() + wait;
  if (st.backoff < 3) ++st.backoff;
  commit();
  String why = modemLastError();
  log("Mobilfunk: Wartezeit " + String(wait) + " s" + (why.length() ? " - " + why : String("")));
}
static void logSignal();
static bool ensureMobile() {
  if (now() < st.nextMobile) return false;
  if (!modemOn || !modemRegistered()) {
    modemOn = modemRegister(cfg.MODEM_REGISTER_S);
    if (modemOn) logSignal();
    if (!modemOn) {
      mobileBackoff();
      return false;
    }
  }
  return true;
}
// signal quality in the debug log after every registration (antenna comparison over days).
static void logSignal() {
  String r = modemSignal();
  int p = r.indexOf("+CSQ:");
  if (p >= 0) log("Signal CSQ " + String(r.substring(p + 5).toInt()) + "/31", true);
}
// copy the announcements to the modem once (they stay in its flash); at most 3 tries per boot.
static void prepareAudio() {
  static uint8_t done = 0, tries = 0;
  if (done == 3 || tries >= 3 || !modemOn) return;
  ++tries;
  if (!(done & 1)) modemDropIfChanged("C:/strom.amr", AUDIO_STROM_LEN); // free space for both first
  if (!(done & 2)) modemDropIfChanged("C:/temp.amr", AUDIO_TEMP_LEN);
  if (!(done & 1) && modemStoreFile("C:/strom.amr", AUDIO_STROM, AUDIO_STROM_LEN)) done |= 1;
  if (!(done & 2) && modemStoreFile("C:/temp.amr", AUDIO_TEMP, AUDIO_TEMP_LEN)) done |= 2;
  if (done == 3) log("Ansagen im Modem bereit", true);
}
static void mobileSuccess() {
  bool was = st.mobileOffline;
  st.mobileFailures = 0;
  st.mobileOffline = false;
  st.backoff = 0;
  st.nextMobile = 0;
  st.mobileDownSince = 0;
  if (was) smsQueue(cfg.CRITICAL_MASK, SMS_NET_BACK);
  if (st.mobileNotified) {
    // "mobile back" mail only to contacts that got the "mobile down" mail (an unsent one is dropped).
    uint8_t mask = 0;
    for (unsigned i = 0; i < 4; ++i) {
      if (st.mail[i] & MAIL_MOBILE_DOWN)
        st.mail[i] &= ~MAIL_MOBILE_DOWN;
      else
        mask |= 1 << i;
    }
    if (mask & enabledMask()) mailQueue(mask & enabledMask(), MAIL_MOBILE_OK);
    st.mobileNotified = false;
    log("Mobilfunk wieder erreichbar (nach Hinweis-Mail)");
  }
}
// Wi-Fi state on mains (hourly probe and mail results). Down for CHANNEL_ALERT_H hours -> info SMS,
// back again -> info SMS to the contacts that got it. On battery the router is usually off: not counted.
static void noteWifi(bool up) {
  if (up) {
    if (!st.wifiDownSince && !st.wifiNotified) return;
    if (st.wifiNotified) {
      uint8_t mask = 0;
      for (unsigned i = 0; i < 4; ++i) {
        if (st.sms[i] & SMS_WIFI_DOWN)
          st.sms[i] &= ~SMS_WIFI_DOWN; // not sent yet: drop it, no "back" SMS either
        else
          mask |= 1 << i;
      }
      if (mask & cfg.CRITICAL_MASK) smsQueue(mask & cfg.CRITICAL_MASK, SMS_WIFI_OK);
      log("WLAN wieder OK (nach Hinweis-SMS)");
    }
    st.wifiDownSince = 0;
    st.wifiNotified = false;
    commit();
    return;
  }
  if (st.supply != 1) return;
  if (!st.wifiDownSince) {
    st.wifiDownSince = now();
    log("WLAN nicht erreichbar");
    commit();
  } else if (!st.wifiNotified && now() - st.wifiDownSince >= cfg.CHANNEL_ALERT_H * 3600ULL) {
    st.wifiNotified = true;
    for (auto &b : st.sms)
      b &= ~SMS_WIFI_OK;
    smsQueue(cfg.CRITICAL_MASK, SMS_WIFI_DOWN);
    log("WLAN seit " + String(cfg.CHANNEL_ALERT_H) + " h gestoert: Hinweis-SMS");
    commit(true);
  }
}
static bool smsTo(unsigned i, const String &body) {
  if (!enabled(i) || !ensureMobile()) return false;
  if (now() - st.budgetStart >= 86400) {
    st.budgetStart = now();
    st.smsBudget = 0;
  }
  if (st.smsBudget >= 100) return false;
  ++st.smsBudget;
  commit();
  bool ok = sendSMS(users[i].phone, body);
  log("SMS Kontakt " + String(i + 1) + (ok ? " angenommen" : " fehlgeschlagen"));
  if (ok)
    mobileSuccess();
  else {
    if (st.mobileFailures < 3) ++st.mobileFailures;
    if (st.mobileFailures >= 3 || st.mobileOffline)
      mobileBackoff();
    else
      st.nextSmsTry = now() + 15;
  }
  commit();
  return ok;
}
// temperature that drives the alarm: the lowest valid value of the sensors in TEMP_ALARM_SENSORS
// (1 inside/board, 2 sensor 1, 4 sensor 2). Sensors not selected keep their role as call veto (warm water).
static int16_t alarmTemp() {
  auto &r = st.reading;
  int16_t v = NA_TEMP;
  const int16_t t[3] = {r.dhtC, r.shortC, r.longC};
  for (unsigned k = 0; k < 3; ++k)
    if ((cfg.TEMP_ALARM_SENSORS & (1 << k)) && t[k] != NA_TEMP && (v == NA_TEMP || t[k] < v)) v = t[k];
  return v;
}
static bool callEligibleTemp() {
  auto &r = st.reading;
  int16_t veto1 = (cfg.TEMP_ALARM_SENSORS & 2) ? NA_TEMP : r.shortC, veto2 = (cfg.TEMP_ALARM_SENSORS & 4) ? NA_TEMP : r.longC;
  return st.tempHighest >= 3 &&
         logic::tempCall(alarmTemp(), veto1, veto2, cfg.AIR_TMIN3_X10, cfg.WATER_CALL_VETO_X10) &&
         now() - st.lastSample <= (uint64_t)max(cfg.SAMPLE_OFFLINE_S, cfg.SAMPLE_BATTERY_S) * stretchSmall() + 30;
}
static void startCalls(uint8_t cause) {
  if ((st.callDoneCauses | st.callCauses) & cause) return;
  if (st.callCauses & 12) { // a real alarm ends a running test call round
    st.callCauses &= ~12;
    if (calling) {
      modemStopPlay();
      hangup();
      calling = false;
      callConnected = false;
    }
  }
  if (!st.callCauses) {
    st.callAttempts = 0;
    st.callAnswered = 0;
    st.nextCall = now();
  }
  st.callCauses |= cause;
  commit(true);
}
static void cancelCause(uint8_t c) {
  st.callCauses &= ~c;
  st.callDoneCauses &= ~c;
  if (!st.callCauses && calling) {
    hangup();
    calling = false;
    callConnected = false;
  }
  if (!st.callCauses) {
    st.callAttempts = 0;
    st.callAnswered = 0;
  }
}
static void evaluateTemperature(bool scheduled) {
  auto &r = st.reading;
  uint32_t fault = (r.dhtC == NA_TEMP ? 1 : 0) | (r.humidity == NA_TEMP ? 2 : 0) |
                   (r.shortC == NA_TEMP ? 4 : 0) | (r.longC == NA_TEMP ? 8 : 0) | (!(r.flags & 1) ? 16 : 0);
  st.sensorFault = fault; // live value for reports
  if (scheduled) {
    // A fault, or its recovery, is mailed only once it has persisted for several scheduled samples,
    // so a single bad read or gauge noise does not mail every contact.
    uint32_t mailFault = fault & FAULT_MAIL_BITS;
    if (mailFault == st.faultCandidate) {
      if (st.faultCount < 255) ++st.faultCount;
    } else {
      st.faultCandidate = mailFault;
      st.faultCount = 1;
    }
    if (st.faultCount >= FAULT_CONFIRM_SAMPLES && mailFault != st.faultReported) {
      st.faultReported = mailFault;
      mailQueue(enabledMask(), MAIL_FAULT);
      log("Sensorstatus geaendert: Maske " + String(mailFault));
      commit();
    }
  }
  int v = alarmTemp();
  if (v == NA_TEMP) return;
  uint8_t desired = logic::level(v, cfg.AIR_TMIN1_X10, cfg.AIR_TMIN2_X10, cfg.AIR_TMIN3_X10);
  int hyst = cfg.HYSTERESIS_X10 * 10;
  if (desired < st.tempLevel) {
    int threshold = st.tempLevel == 3   ? cfg.AIR_TMIN3_X10
                    : st.tempLevel == 2 ? cfg.AIR_TMIN2_X10
                                        : cfg.AIR_TMIN1_X10;
    if (v < threshold * 10 + hyst) desired = st.tempLevel;
  }
  if (desired == st.tempCandidate) {
    if (st.tempCount < 3) ++st.tempCount;
  } else {
    st.tempCandidate = desired;
    st.tempCount = 1;
  }
  if (st.tempCount >= cfg.CONFIRM_SAMPLES && desired != st.tempLevel) {
    uint8_t previous = st.tempLevel;
    st.tempLevel = desired;
    if (desired < 3) st.callDoneCauses &= ~2; // reaching level 3 again is a new call trigger
    if (desired == 3 && previous < 3 && st.tempHighest >= 3) {
      smsQueue(cfg.CRITICAL_MASK, SMS_TEMP_CRIT); // level 3 again: alarm SMS + mail again
      mailQueue(cfg.CRITICAL_MASK, MAIL_TEMP);
      log("Temperaturalarm Stufe 3 erneut");
    }
    if (desired > st.tempHighest) {
      st.tempHighest = desired;
      mailQueue(cfg.CRITICAL_MASK, MAIL_TEMP); // mail at every level (2/3 also SMS)
      if (desired >= 2) smsQueue(cfg.CRITICAL_MASK, desired == 3 ? SMS_TEMP_CRIT : SMS_TEMP);
      log("Temperaturalarm Stufe " + String(desired));
    }
    if (!desired) {
      for (auto &b : st.sms)
        b &= ~(SMS_TEMP | SMS_TEMP_CRIT);
      if (st.tempHighest >= 2) smsQueue(cfg.CRITICAL_MASK, SMS_TEMP_OK);
      mailQueue(cfg.CRITICAL_MASK, MAIL_TEMP_OK);
      st.tempHighest = 0;
      cancelCause(2);
    }
    commit(true);
  }
  if (callEligibleTemp()) startCalls(2);
}
static void addExtreme(Extreme &e, int16_t v, time_t t) {
  if (v == NA_TEMP) return;
  if (!e.count || v < e.low) {
    e.low = v;
    e.lowTime = t;
  }
  if (!e.count || v > e.high) {
    e.high = v;
    e.highTime = t;
  }
  if (e.count < UINT32_MAX) ++e.count;
}
static void monthUpdate() {
  time_t t = time(nullptr);
  if (t < 1767225600) return;
  struct tm tm {};
  localtime_r(&t, &tm);
  uint32_t id = (tm.tm_year + 1900) * 100 + tm.tm_mon + 1;
  if (st.month.id && id < st.month.id) return;
  if (st.month.id && id > st.month.id) {
    Month m = st.month;
    m.pending = cfg.MONTHLY_MASK & enabledMask();
    if (!saveMonth(m)) {
      log("Monatsstatistik: SD nicht verfuegbar");
      if (st.deferred[0].id && st.deferred[1].id) {
        st.deferred[0] = st.deferred[1];
        st.deferred[1] = m;
        ++st.monthDropped;
      } else if (!st.deferred[0].id)
        st.deferred[0] = m;
      else
        st.deferred[1] = m;
    }
    st.month = Month{};
    st.lastMonth = m.id;
    commit(true);
  }
  if (!st.month.id) st.month.id = id;
}
// Low-battery warning while on battery: one SMS + mail at LOW_BATT_PCT, one SMS at CRIT_BATT_PCT, each
// confirmed by two scheduled samples in a row (voltage dips while the modem transmits). Rearmed when
// mains power returns.
static void evaluateBattery() {
  int p = battPct();
  if (st.supply != 2 || p < 0) {
    st.battLowCount = 0;
    return;
  }
  uint8_t level = p <= cfg.CRIT_BATT_PCT ? 2 : p <= cfg.LOW_BATT_PCT ? 1 : 0;
  if (level <= st.battWarn) {
    st.battLowCount = 0;
    return;
  }
  if (++st.battLowCount < 2) return;
  st.battLowCount = 0;
  st.battWarn = level;
  if (level == 2) {
    smsQueue(cfg.CRITICAL_MASK, SMS_BATT_CRIT);
    mailQueue(enabledMask(), MAIL_BATT); // also by mail
  } else {
    smsQueue(cfg.CRITICAL_MASK, SMS_BATT_LOW);
    mailQueue(enabledMask(), MAIL_BATT);
  }
  log("Akku-Warnung Stufe " + String(level) + ": " + String(p) + " %");
  commit(true);
}
static void measure(bool scheduled) {
  st.reading = readSensors((Supply)st.supply);
  if (ENABLE_LOCAL_TEST_INPUT && testOverride) {
    st.reading.dhtC = testAir;
    st.reading.shortC = testW1;
    st.reading.longC = testW5;
  }
  st.lastSample = now();
  if (scheduled) {
    ++st.sampleCount;
    log("DEBUG Messung " + String((unsigned long long)st.sampleCount) +
            " Gauge-Versuche=" + String(st.reading.attempts) + " Reset=" + String((int)esp_reset_reason()) + " RAM=" +
            String(ESP.getFreeHeap() / 1024) + "k/" + String(ESP.getMinFreeHeap() / 1024) + "k/" +
            String(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024) + "k",
        true);
    monthUpdate();
    time_t t = time(nullptr);
    if (t >= 1767225600 && st.month.id) {
      struct tm tm {};
      localtime_r(&t, &tm);
      if (st.month.id == (uint32_t)((tm.tm_year + 1900) * 100 + tm.tm_mon + 1)) {
        auto &r = st.reading;
        int16_t values[] = {r.dhtC, r.humidity, r.shortC, r.longC};
        for (unsigned i = 0; i < 4; ++i)
          addExtreme(st.month.v[i], values[i], t);
        if (st.month.samples < UINT32_MAX) ++st.month.samples;
      }
    }
    logReading(st.reading, localStamp());
  }
  evaluateTemperature(scheduled);
  if (scheduled) evaluateBattery();
  if (scheduled) {
    unsigned delayS = st.supply == 1     ? cfg.SAMPLE_MAINS_S
                      : (st.mobileOffline ? cfg.SAMPLE_OFFLINE_S : cfg.SAMPLE_BATTERY_S) * stretchSmall();
    if (st.tempCandidate == 3 && st.tempCount < cfg.CONFIRM_SAMPLES) delayS = 5;
    st.nextSample = now() + delayS;
    commit(false);
  }
}
// Battery voltage of the last sample (gauge), 0 if not valid. Up to one sample interval old: good enough,
// because the header alone already drops below EXT_MIN_MV the moment the external supply goes away.
static uint16_t lastVbatMv() {
  return (st.reading.flags & 1) ? st.reading.gaugeMv : 0;
}
static void powerCheck() {
  uint16_t mv = readHeaderMv();
  Supply raw = classifySupply(mv, lastVbatMv());
  st.reading.headerMv = mv;
  if (raw == Supply::Unknown) {
    // Between the thresholds: keep the current state and check again at the normal interval (;
    // before, a 2 s re-check kept the ESP awake on battery).
    candidateCount = 0;
    restoreSince = 0;
    st.nextPower = now() + (st.supply == 1 ? cfg.POWER_CHECK_MAINS_S : batteryCheckS());
    return;
  }
  if (raw != candidate) {
    candidate = raw;
    candidateCount = 1;
    restoreSince = now();
  } else if (candidateCount < 3)
    ++candidateCount;
  bool change = (uint8_t)raw != st.supply;
  if (change && raw == Supply::External && st.outage) {
    if (now() - restoreSince < (uint64_t)cfg.POWER_RESTORE_S) {
      st.nextPower = now() + 2;
      return;
    }
  } else if (change && candidateCount < 2) {
    fastRecheck = true; // confirm after POWER_FAST_MS (was 1 s)
    fastRecheckAt = millis();
    st.nextPower = now() + 1;
    return;
  }
  if (change) {
    st.supply = (uint8_t)raw;
    log(powerText());
    if (raw == Supply::Battery && !st.outage) {
      st.outage = true;
      st.outageStart = now();
      st.powerLevel = 0;
      st.nextReminder = 0;
      wifiKnownDown = false;
      st.wifiProbe = 0;
    }
    if (raw == Supply::External && !st.outage) st.unknownOutage = false;
    if (raw == Supply::External && st.outage) {
      st.lastOutage = now() - st.outageStart;
      bool longOutage =
          st.powerLevel > 0 || logic::powerLevel(st.lastOutage, cfg.POWER_SMS_MIN, cfg.POWER_CALL_MIN) >= 1;
      for (auto &b : st.sms)
        b &= ~(SMS_POWER | SMS_POWER_CRIT | SMS_REMINDER | SMS_BATT_LOW | SMS_BATT_CRIT);
      for (auto &b : st.mail)
        b &= ~MAIL_POWER; // outage mail not sent yet: the restore mail covers it
      st.battWarn = 0;
      st.battLowCount = 0;
      if (longOutage) smsQueue(cfg.CRITICAL_MASK, SMS_RESTORED);
      // a short outage (no SMS sent, e.g. a glitch at the first start) is reported only to DEBUG
      // contacts; INFO contacts get the restore mail only after a real outage.
      uint8_t restoreMask = 0;
      for (unsigned i = 0; i < 4; ++i)
        if (longOutage || isDebug(i)) restoreMask |= 1 << i;
      mailQueue(enabledMask() & restoreMask, MAIL_POWER_OK);
      st.outage = false;
      st.powerLevel = 0;
      st.unknownOutage = false;
      cancelCause(1);
      st.nextMobile = 0;
      st.nextPoll = 0;
      st.nextWifiCheck = 0;
      // The router usually restarts with the mains power: give it time before the first mail
      // attempt so the restoration mail does not fail (and count) while Wi-Fi is still booting.
      for (unsigned i = 0; i < 4; ++i)
        if (st.mail[i]) st.mailDue[i] = now() + ROUTER_BOOT_WAIT_S;
      wifiKnownDown = false;
      st.wifiProbe = 0;
    }
    commit(true);
  }
  st.nextPower = now() + (st.supply == 1 ? cfg.POWER_CHECK_MAINS_S : batteryCheckS());
}
static void powerAlarms() {
  if (!st.outage || st.supply != 2 || candidate == Supply::External) return;
  uint64_t age = now() - st.outageStart;
  if (st.powerLevel == 0 && logic::powerLevel(age, cfg.POWER_SMS_MIN, cfg.POWER_CALL_MIN) >= 1) {
    wifiKnownDown = !wifiConnect(10000);
    st.wifiProbe = wifiKnownDown ? 2 : 1;
    st.nextWifiCheck = now() + 1800;
    wifiStop();
    st.powerLevel = 1;
    smsQueue(cfg.CRITICAL_MASK, SMS_POWER);
    if (!wifiKnownDown) mailQueue(cfg.CRITICAL_MASK, MAIL_POWER); // Wi-Fi still up -> also by mail
    commit(true);
  }
  if (st.powerLevel < 2 && logic::powerLevel(age, cfg.POWER_SMS_MIN, cfg.POWER_CALL_MIN) == 2) {
    st.powerLevel = 2;
    smsQueue(cfg.CRITICAL_MASK, SMS_POWER_CRIT);
    if (!wifiKnownDown) mailQueue(cfg.CRITICAL_MASK, MAIL_POWER); // also by mail
    st.nextReminder = now() + cfg.POWER_REMINDER_MIN * 60ULL;
    startCalls(1);
    commit(true);
  }
  if (st.powerLevel == 2 && now() >= st.nextReminder) {
    // at most REMINDER_MAX_DAY reminder rounds in 24 h.
    if (!st.reminderWindow || now() - st.reminderWindow >= 86400) {
      st.reminderWindow = now();
      st.reminderCount = 0;
    }
    if (st.reminderCount < cfg.REMINDER_MAX_DAY) {
      smsQueue(cfg.REMINDER_MASK, SMS_REMINDER);
      ++st.reminderCount;
    } else
      log("Erinnerungs-SMS: Tageslimit erreicht", true);
    st.nextReminder = now() + cfg.POWER_REMINDER_MIN * 60ULL;
    commit();
  }
}
static void handleIncoming(const String &n);
static uint64_t quietUntil = 0;  // modem settles after a call before the next SMS or dial
static uint8_t dialFails = 0;
// after each call the inbox is read before the next dial, so a STOP sent during a call works
// before the next call (before: SMS were only read after the whole round, STOP then found nothing).
static bool pollBeforeDial = false;
static uint64_t lastRoundEnd = 0; // STOP shortly after the round ended gets a clear reply
static uint64_t pollBeforeDialSince = 0;
static void processCallsInner() {
  uint8_t eligible = 0;
  if ((st.callCauses & 1) && st.outage && st.powerLevel == 2 && candidate != Supply::External) eligible |= 1;
  if ((st.callCauses & 2) && callEligibleTemp()) eligible |= 2;
  eligible |= st.callCauses & 12; // test rounds (4 power, 8 temperature)
  if (calling) {
    if (!(eligible & callInProgressCauses)) {
      hangup();
      calling = false;
      callConnected = false;
      st.nextCall = now() + cfg.CALL_PAUSE_S;
      commit(true);
      return;
    }
    if (now() < nextCallPoll) return;
    nextCallPoll = now() + 1;
    if (callConnected) {
      if (now() >= callEnd) {
        modemStopPlay();
        // a connected call (person or voicemail) no longer ends the sequence. Every contact is
        // called twice in a row, so the second call arrives within 3 minutes and breaks through
        // iPhone "Do Not Disturb"/Focus ("repeated calls"), also at night.
        hangup();
        calling = false;
        callConnected = false;
        st.nextCall = now() + cfg.CALL_PAUSE_S;
        commit(true);
      }
      return;
    }
    int s = callStatus();
    if (s == 0) {
      callConnected = true;
      // play the announcement into the call (also onto voicemail), hang up when it has ended.
      bool power = callInProgressCauses & 5;
      bool played = modemPlayRemote(power ? "C:/strom.amr" : "C:/temp.amr");
      callEnd = now() + (played ? (power ? AUDIO_STROM_S : AUDIO_TEMP_S) + 1 : 2);
      log(String("Anruf verbunden (Person oder Mailbox)") + (played ? ", Ansage laeuft" : ", Ansage FEHLER"));
      st.callAnswered = 1;
      commit(true);
      return;
    }
    if (s == 2 || now() >= callEnd) {
      hangup();
      calling = false;
      st.nextCall = now() + cfg.CALL_PAUSE_S;
      commit(true);
    }
    return;
  }
  if (!eligible || now() < st.nextCall || now() < st.nextMobile) return;
  if ((eligible & 1) && classifySupply(readHeaderMv(), lastVbatMv()) == Supply::External) {
    eligible &= ~1;
    if (!eligible) return;
  }
  for (unsigned i = 0; i < 4; ++i)
    if (st.smsBudget < 100 &&
        ((st.sms[i] & ~st.smsTried[i]) & (SMS_POWER_CRIT | SMS_TEMP_CRIT | SMS_TEST_POWER | SMS_TEST_TEMP)))
      return; // send priority SMS first
  if (st.callAttempts >= 8) {
    // All configured contacts called twice. Only if no call connected at all: final SMS.
    if (!st.callAnswered && (eligible & 3)) smsQueue(cfg.CRITICAL_MASK, SMS_NO_ANSWER);
    if (eligible & 12) log(String("Test-Anrufrunde beendet, ") + (st.callAnswered ? "Anruf verbunden" : "niemand erreicht"));
    st.callAnswered = 0;
    st.callDoneCauses |= eligible & 3;
    st.callCauses &= ~eligible;
    lastRoundEnd = now();
    if (!st.callCauses) st.callAttempts = 0;
    commit(true);
    return;
  }
  unsigned i = logic::contact(st.callAttempts);
  if (!(cfg.CALL_MASK & (1 << i)) || !enabled(i)) {
    st.callAttempts = (i + 1) * 2;
    commit(true);
    return;
  }
  if (now() < quietUntil) return;
  if (pollBeforeDial && now() - pollBeforeDialSince < 90) return;
  pollBeforeDial = false;
  if (!ensureMobile()) return;
  handleIncoming(modemRejectIncoming());
  prepareAudio();
  callInProgressCauses = eligible;
  ++st.callAttempts;
  st.nextCall = now() + cfg.CALL_PAUSE_S;
  commit(true);
  if (dial(users[i].phone)) {
    dialFails = 0;
    calling = true;
    callConnected = false;
    callEnd = now() + cfg.CALL_RING_S;
    nextCallPoll = now() + 3;
    log("Anruf Kontakt " + String(i + 1) + " Versuch " + String((st.callAttempts - 1) % 2 + 1));
  } else {
    // a failed dial (modem still busy after the last call) does not use up the attempt: try again
    // in 10 s, at most 3 times; the second call to a contact must come within 3 min (iPhone Focus).
    log("Anruf Kontakt " + String(i + 1) + " nicht moeglich: " + modemDialError());
    if (++dialFails < 3) --st.callAttempts;
    else dialFails = 0;
    st.nextCall = now() + 10;
    commit(true);
  }
}
static void processCalls() {
  bool was = calling;
  processCallsInner();
  if (was && !calling) {
    quietUntil = now() + 8;
    pollBeforeDial = true;
    pollBeforeDialSince = now();
    st.nextPoll = 0;
  }
}
static bool processSmsQueue() {
  if (calling || now() < quietUntil || now() < st.nextMobile || now() < st.nextSmsTry ||
      (st.smsBudget >= 100 && now() - st.budgetStart < 86400))
    return false;
  for (unsigned pass = 0; pass < 2; ++pass)
    for (unsigned i = 0; i < 4; ++i) {
      uint32_t bits = st.sms[i];
      if (pass == 0 && !(bits & ~st.smsTried[i])) continue;
      if (!bits || !enabled(i)) continue;
      if (!ensureMobile()) return true;
      if (st.mobileOffline) bits |= SMS_NET_BACK;
      String msg = statusSMS(bits, !isDebug(i));
      st.smsTried[i] |= bits;
      bool ok = smsTo(i, msg);
      if (ok) {
        st.smsSent[i] |= bits;
        st.sms[i] &= ~bits;
        st.smsTried[i] &= ~bits;
        if (bits & SMS_MAIL_FAIL) st.fallback[i] = 2;
        commit();
      } else if (now() >= st.nextMobile) {
        st.nextPoll = now() + 5;
        delay(1000);
      }
      return true;
    }
  return false;
}
static String monthBody(const Month &m) {
  String b = String(TXT_BETREFF_MONAT) + " " + String(m.id / 100) + "/" + String(m.id % 100) +
             "\nMessungen: " + String(m.samples) + "\n";
  const String names[] = {String(TXT_LUFT) + " C", String(TXT_FEUCHTE) + " %", String(TXT_EXT1) + " C",
                          String(TXT_EXT2) + " C"};
  for (unsigned i = 0; i < 4; ++i) {
    auto &e = m.v[i];
    if (!e.count) {
      b += names[i] + ": keine gueltigen Messwerte\n";
      continue;
    }
    b += names[i] + ": Min " + val(e.low) + " (" + (e.lowTime ? localStamp(e.lowTime) : String(TXT_ZEIT_UNBEKANNT)) +
         ") Max " + val(e.high) + " (" + (e.highTime ? localStamp(e.highTime) : String(TXT_ZEIT_UNBEKANNT)) +
         ") n=" + String(e.count) + "\n";
  }
  return b + "Verworfene Monatsarchive: " + String(st.monthDropped) + "\n\n";
}
// INFO mail: the same short text as the INFO SMS (monthly report: lowest/highest values only).
static String infoMailBody(uint16_t bits, uint32_t alarmBits, const Month *m) {
  uint32_t sb = 0;
  if (bits & MAIL_POWER) sb |= st.powerLevel >= 2 ? SMS_POWER_CRIT : SMS_POWER;
  if (bits & MAIL_POWER_OK) sb |= SMS_RESTORED;
  if (bits & MAIL_TEMP) sb |= st.tempLevel >= 3 ? (uint32_t)SMS_TEMP_CRIT : st.tempLevel == 2 ? (uint32_t)SMS_TEMP : 0u;
  if (bits & MAIL_TEMP_OK) sb |= SMS_TEMP_OK;
  if (bits & MAIL_BATT) sb |= st.battWarn >= 2 ? SMS_BATT_CRIT : SMS_BATT_LOW;
  if (bits & MAIL_ALARM) sb |= alarmBits;
  String b;
  if (m) {
    b = String(TXT_BETREFF_MONAT) + " " + String(m->id % 100) + "/" + String(m->id / 100) + "\n";
    const char *names[] = {TXT_LUFT, nullptr, TXT_EXT1, TXT_EXT2};
    for (unsigned k = 0; k < 4; ++k) {
      if (!names[k] || !m->v[k].count) continue;
      b += String(names[k]) + ": tiefste " + gradText(m->v[k].low) + ", hoechste " + gradText(m->v[k].high) + "\n";
    }
    b += "\n";
  }
  return b + infoSMS(sb) + "\n";
}
static void mailOutcome(unsigned i, bool ok) {
  if (ok) {
    st.mailFail[i] = 0;
    st.fallback[i] = 0;
    st.sms[i] &= ~SMS_MAIL_FAIL;
  } else {
    st.mailFail[i] = logic::failure(st.mailFail[i]);
    if (logic::fallback(st.mailFail[i], st.fallback[i])) {
      st.fallback[i] = 1;
      if (isDebug(i)) st.sms[i] |= SMS_MAIL_FAIL;
    }
  }
  unsigned mult = st.mailFail[i] > 3 ? 4 : 1;
  st.mailDue[i] = now() + cfg.MAIL_RETRY_MIN * 60ULL * mult;
  commit();
}
static String userLine(unsigned k);
static bool processMail() {
  if (calling) return false;
  static uint64_t nextMonthScan = 0;
  bool monthDue = false;
  time_t t = time(nullptr);
  if (t >= 1767225600) {
    struct tm tm {};
    localtime_r(&t, &tm);
    monthDue = tm.tm_mday > 1 || tm.tm_hour >= cfg.MONTH_REPORT_HOUR;
  }
  for (unsigned i = 0; i < 4; ++i) {
    if (!enabled(i) || now() < st.mailDue[i]) continue;
    uint16_t bits = st.mail[i];
    Month m{};
    bool monthly = false;
    if (!bits && monthDue && now() >= nextMonthScan) monthly = findMonth(i, m);
    if (bits & MAIL_ALARM && !((st.sms[i] | st.smsMailed[i]) & SMS_ALARM_BITS)) {
      st.mail[i] &= ~MAIL_ALARM; // the SMS went out in the meantime
      bits &= ~MAIL_ALARM;
    }
    if (!bits && !monthly) continue;
    if (st.supply == 2 && wifiKnownDown) {
      if (now() < st.nextWifiCheck) {
        st.mailDue[i] = st.nextWifiCheck;
        dropDeliveredMail(i);
        continue;
      }
      st.nextWifiCheck = now() + 1800;
      if (!wifiConnect(10000)) {
        wifiStop();
        st.mailDue[i] = st.nextWifiCheck;
        dropDeliveredMail(i);
        continue;
      }
      wifiStop();
      wifiKnownDown = false;
      st.wifiProbe = 1;
    }
    if (!plausibleTime(time(nullptr)) && modemOn) syncFromModem(); // so TLS can be validated without NTP
    if (now() - st.lastSample > 30) measure(false);
    String subj = String(TXT_GERAET) + " - " + TXT_BETREFF_STATUS, body = detail();
    if (monthly) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_MONAT + " " + String(m.id);
      body = monthBody(m) + body;
    }
    if (bits & MAIL_BOOT) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_START;
      body += "\n" + oneWireReport();
    }
    if (bits & MAIL_POWER_OK) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_STROM_OK;
      body += String(TXT_MAIL_AUSFALLDAUER) + " " + String((unsigned long long)st.lastOutage) + " s\n";
    }
    if (bits & MAIL_BATT) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_AKKU;
    }
    if (bits & MAIL_SELFTEST) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_SELBSTTEST;
      body = String(TXT_MAIL_SELBSTTEST) + "\n" + (selfTestReport.length() ? selfTestReport : modemLastError()) + "\n\n" + body;
    }
    if (bits & MAIL_MOBILE_OK) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_MOBIL_OK;
      body = String(TXT_MAIL_MOBIL_OK) + "\n\n" + body;
    }
    if (bits & MAIL_MOBILE_DOWN) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_MOBIL_AUS;
      body = String(TXT_MAIL_MOBIL_AUS) + " " +
             String((unsigned long)(st.mobileDownSince ? (now() - st.mobileDownSince) / 3600 : cfg.CHANNEL_ALERT_H)) +
             "\n" + modemLastError() + "\n\n" + body;
    }
    if (bits & MAIL_TEMP) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_TEMP;
      body = String(TXT_MAIL_ALARMSTUFE) + " " + String(st.tempLevel) + "\n\n" + body;
    }
    if (bits & MAIL_TEMP_OK) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_TEMP_OK;
    }
    if (bits & MAIL_POWER) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_STROMAUSFALL;
      body = String(TXT_MAIL_STROMAUSFALL) + "\n\n" + body;
    }
    uint32_t alarmBits = (st.sms[i] | st.smsMailed[i]) & SMS_ALARM_BITS;
    if ((bits & MAIL_ALARM) && alarmBits) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_ALARM_MAIL;
      body = String(TXT_MAIL_ALARM_SMS) + "\n" + statusSMS(alarmBits) + "\n\n" + body;
    }
    if (bits & MAIL_FAULT) {
      body += String(TXT_MAIL_SYSTEMWARNUNG) + "\n" + TXT_MAIL_GESTOERT + " " + faultText(st.faultReported) + "\n";
    }
    if (bits & MAIL_SETTINGS) {
      subj = String(TXT_GERAET) + " - " + TXT_BETREFF_KONFIG;
      body += "\nKontakte" + String(usersFromSms ? " (per SMS geaendert)" : " (config_users.h)") + ":\n";
      for (unsigned k = 0; k < 4; ++k)
        body += userLine(k) + " " + users[k].email + "\n";
      body += "\n" + String(TXT_MAIL_EINST_GESPEICHERT) + "\n" + settingsJson(saved) + "\n" + TXT_MAIL_EINST_AKTIV +
              "\n" + settingsJson(cfg) + "\n" + TXT_MAIL_EINST_HINWEIS + "\n";
    }
    if (!isDebug(i) && !(bits & MAIL_SETTINGS)) body = infoMailBody(bits, alarmBits, monthly ? &m : nullptr);
    MailResult result = sendMail(users[i].email, asciiDe(subj), asciiDe(body));
    if (result == MailResult::NoWifi && st.supply == 2) {
      // On battery the router is usually unpowered too: a failed Wi-Fi connect is a deferral,
      // not a mail failure, and does not count toward the 3x fallback SMS (MAIL-01/MAIL-03).
      wifiKnownDown = true;
      st.wifiProbe = 2;
      st.nextWifiCheck = now() + 1800;
      st.mailDue[i] = st.nextWifiCheck;
      log("E-Mail Kontakt " + String(i + 1) + " zurueckgestellt (Akkubetrieb, kein WLAN)");
      dropDeliveredMail(i);
      commit();
      return true;
    }
    if (result == MailResult::NoWifi && st.supply == 1 && now() - st.healthySince < WIFI_GRACE_S) {
      // shortly after a start the router or Wi-Fi may still be coming up: try again in 1 min
      // without counting a mail failure.
      st.mailDue[i] = now() + 60;
      log("E-Mail Kontakt " + String(i + 1) + " zurueckgestellt (WLAN noch nicht bereit)");
      commit();
      return true;
    }
    if (result != MailResult::NoWifi && st.supply == 2) {
      wifiKnownDown = false;
      st.wifiProbe = 1;
    }
    noteWifi(result != MailResult::NoWifi);
    bool ok = result == MailResult::Sent;
    log("E-Mail Kontakt " + String(i + 1) + (ok ? String(" angenommen") : " fehlgeschlagen: " + mailLastError()));
    if (ok) {
      st.mail[i] &= ~bits;
      if (monthly && !markMonth(m, i)) log("Monatsbericht: Empfangsstatus nicht gespeichert");
      if (st.mobileOffline) {
        // the mail reached the contact; SMS still waiting for the mobile network are not sent later.
        uint32_t covered = (bits & MAIL_ALARM) ? alarmBits : 0;
        for (auto &p : PAIRS)
          if (bits & p.mail) covered |= p.sms;
        if (st.sms[i] & covered) log("SMS Kontakt " + String(i + 1) + " entfaellt (E-Mail zugestellt)");
        st.sms[i] &= ~covered;
        st.smsTried[i] &= ~covered;
      }
    } else
      dropDeliveredMail(i);
    mailOutcome(i, ok);
    return true;
  }
  nextMonthScan = now() + 60;
  return false;
}
static int senderIndex(String s) {
  s.trim();
  if (s.startsWith("00")) s = "+" + s.substring(2);
  for (unsigned i = 0; i < 4; ++i)
    if (enabled(i) && s == users[i].phone) return i;
  return -1;
}
static String normalizeCommand(String in) {
  in.replace('\t', ' ');
  in.replace('\r', ' ');
  in.replace('\n', ' ');
  in.trim();
  String out;
  for (unsigned k = 0; k < in.length(); ++k)
    if (in[k] != ' ' || (out.length() && out[out.length() - 1] != ' ')) out += in[k];
  out.toUpperCase();
  return out;
}
static void reply(unsigned i, const String &s) {
  smsTo(i, asciiDe(s).substring(0, 160));
}
// test alarm: marked test SMS to CRITICAL_MASK, then the call round with the announcement.
// Real alarm state is not touched; refused while a real alarm or call round is running.
static bool startTest(bool power) {
  if (st.callCauses || calling || st.powerLevel || st.tempLevel >= 2) return false;
  smsQueue(cfg.CRITICAL_MASK, power ? SMS_TEST_POWER : SMS_TEST_TEMP);
  st.callCauses |= power ? 4 : 8;
  st.callAttempts = 0;
  st.callAnswered = 0;
  st.nextCall = now();
  log(String("Test gestartet: ") + (power ? "Stromausfall" : "Temperatur"));
  commit(true);
  return true;
}
// STOP ends the running call round (real alarm or test). The alarm itself stays (SMS, reminders);
// its calls are not repeated in this outage / until the temperature has recovered.
static bool stopCalls() {
  if (!st.callCauses && !calling) return false; // see stopReply
  if (calling) {
    modemStopPlay();
    hangup();
    calling = false;
    callConnected = false;
  }
  st.callDoneCauses |= st.callCauses & 3;
  st.callCauses = 0;
  st.callAttempts = 0;
  st.callAnswered = 0;
  log("Anrufrunde mit STOP beendet");
  commit(true);
  return true;
}
// an SMS sent in UCS2 (some phones do that for special characters) arrives as a hex string in GSM text
// mode ("004E00650074..."); decode it to plain text.
static String decodeUcs2(const String &in) {
  String t = in;
  t.trim();
  if (t.length() < 4 || t.length() % 4) return in;
  for (unsigned k = 0; k < t.length(); ++k)
    if (!isxdigit((unsigned char)t[k])) return in;
  String out;
  for (unsigned k = 0; k < t.length(); k += 4) {
    long c = strtol(t.substring(k, k + 4).c_str(), nullptr, 16);
    out += (c >= 32 && c < 127) ? (char)c : ' ';
  }
  return out;
}
static String netInfo() { // "Netz: Telekom.de, Signal 18/31"
  modemRaw("AT+COPS=3,0"); // operator as name ("Vodafone.de") instead of the number ("26202")
  String csq = modemSignal(), cops = modemRaw("AT+COPS?");
  int p = csq.indexOf("+CSQ:");
  int q = p >= 0 ? csq.substring(p + 5).toInt() : 99;
  int a = cops.indexOf('"'), b = a >= 0 ? cops.indexOf('"', a + 1) : -1;
  String op = (a >= 0 && b > a) ? cops.substring(a + 1, b) : String("?");
  return String(TXT_ANTWORT_NETZ) + " " + op + ", Signal " + (q == 99 ? String("?") : String(q)) + "/31";
}
static const char *HELP_TEXT = "Befehle: STATUS, STATUS MAIL, STATUS ALL, STATUS SMS ALL, STOP, TEST STROM, TEST TEMP, "
                               "NETZ, GUTHABEN, USER, GET/SET NAME WERT, REBOOT, RESET";
// USER LIST | USER <1-4> <+49...> <mail> [INFO|DEBUG] | USER <1-4> DEL | USER RESET. DEBUG contacts only;
// at least one DEBUG contact must remain. Stored in NVS; USER RESET goes back to config_users.h.
static String userLine(unsigned k) {
  if (!users[k].phone[0]) return String(k + 1) + " -";
  return String(k + 1) + " " + users[k].phone + (users[k].level == DEBUG ? " D" : " I");
}
static void clearContactState(unsigned k) {
  st.sms[k] = st.smsTried[k] = st.smsSent[k] = st.smsMailed[k] = 0;
  st.mail[k] = 0;
  st.mailFail[k] = st.fallback[k] = 0;
}
static String userCommand(unsigned i, const String &raw) {
  if (!isDebug(i)) return TXT_ANTWORT_USER_NUR_DEBUG;
  String t = raw;
  t.replace('\t', ' ');
  t.replace('\n', ' ');
  while (t.indexOf("  ") >= 0)
    t.replace("  ", " ");
  String part[6];
  unsigned n = 0;
  for (int p = 0; n < 6 && p < (int)t.length();) {
    int q = t.indexOf(' ', p);
    if (q < 0) q = t.length();
    part[n++] = t.substring(p, q);
    p = q + 1;
  }
  String a1 = part[1];
  a1.toUpperCase();
  if (a1 == "LIST" || n == 1) {
    String r = String(usersFromSms ? "Kontakte (per SMS): " : "Kontakte: ");
    for (unsigned k = 0; k < 4; ++k)
      r += userLine(k) + (k < 3 ? ", " : "");
    return r;
  }
  if (a1 == "RESET") {
    eraseBlob("users");
    loadUsers();
    for (unsigned k = 0; k < 4; ++k)
      clearContactState(k);
    commit(true);
    log("Kontakte auf config_users.h zurueckgesetzt (Kontakt " + String(i + 1) + ")");
    return TXT_ANTWORT_USER_RESET;
  }
  int k = a1.toInt() - 1;
  if (k < 0 || k > 3 || a1.length() != 1) return TXT_ANTWORT_USER_FORMAT;
  Contact before[4];
  memcpy(before, users, sizeof users);
  String a2 = part[2];
  a2.toUpperCase();
  if (a2 == "DEL" || a2 == "LOESCHEN") {
    users[k] = Contact{};
  } else {
    String phone = part[2], mail = part[3], lvl = part[4];
    if (phone.startsWith("00")) phone = "+" + phone.substring(2);
    mail.toLowerCase();
    lvl.toUpperCase();
    if (!phoneValid(phone) || mail.indexOf('@') < 1 || mail.length() > 63 || (lvl.length() && lvl != "INFO" && lvl != "DEBUG"))
      return TXT_ANTWORT_USER_FORMAT;
    for (unsigned j = 0; j < 4; ++j)
      if ((int)j != k && phone == users[j].phone) return TXT_ANTWORT_USER_DOPPELT;
    Contact c{};
    snprintf(c.phone, sizeof c.phone, "%s", phone.c_str());
    snprintf(c.email, sizeof c.email, "%s", mail.c_str());
    c.level = lvl == "DEBUG" ? DEBUG : INFO;
    users[k] = c;
  }
  bool anyDebug = false;
  for (unsigned j = 0; j < 4; ++j)
    if (enabled(j) && users[j].level == DEBUG) anyDebug = true;
  if (!anyDebug) {
    memcpy(users, before, sizeof users);
    return TXT_ANTWORT_USER_LETZTER;
  }
  if (!saveUsers()) {
    memcpy(users, before, sizeof users);
    return TXT_ANTWORT_SD_FEHLER;
  }
  usersFromSms = true;
  clearContactState(k);
  commit(true);
  log("Kontakt " + String(k + 1) + " geaendert per SMS von Kontakt " + String(i + 1) + ": " + userLine(k));
  return String(TXT_ANTWORT_USER_OK) + " " + userLine(k) + (users[k].email[0] ? String(" ") + users[k].email : String(""));
}
// prepaid balance by USSD (BALANCE_USSD), kept in the state for the DEBUG mail.
static bool queryBalance() {
  if (!BALANCE_USSD[0] || !modemOn) return false;
  String r = decodeUcs2(modemUssd(BALANCE_USSD));
  delay(2000); // let the modem settle before the reply SMS
  if (!modemRegistered()) { // modem hung after the USSD request: power-cycle it right away
    log("Mobilfunk nach Guthabenabfrage nicht registriert: Modem wird neu gestartet", true);
    modemOff();
    modemOn = false;
    modemOn = modemRegister(cfg.MODEM_REGISTER_S);
  }
  r.replace("\r", " ");
  r.replace("\n", " ");
  r.trim();
  // Vodafone answers *100# with a menu ("Waehlen Sie bitte aus: 1 Aufladen ..."): keep only the text before it.
  int menu = r.indexOf("hlen Sie");
  if (menu > 2) {
    int cut = r.lastIndexOf(' ', menu);
    r = r.substring(0, cut > 0 ? cut : menu);
    r.trim();
  }
  if (!r.length()) {
    log("Guthabenabfrage ohne Antwort", true);
    return false;
  }
  snprintf(st.balance, sizeof st.balance, "%s", asciiDe(r).c_str());
  st.balanceTime = time(nullptr);
  log("Guthaben: " + String(st.balance), true);
  commit();
  return true;
}
static void command(unsigned i, String cmd) {
  // Commands are case-insensitive and tolerate extra spaces ("status mail" == "STATUS MAIL").
  // Access control is the sender allowlist in config_users.h; there is no signing.
  String raw = decodeUcs2(cmd);
  raw.trim();
  cmd = normalizeCommand(raw);
  if (cmd.length() > 160 || !cmd.length()) return;
  log("SMS-Befehl Kontakt " + String(i + 1) + ": " + cmd.substring(0, 40));
  if (cmd == "STATUS") {
    measure(false);
    reply(i, statusSMS(0, !isDebug(i)));
  } else if (cmd == "STATUS SMS ALL") {
    // Short status SMS to every configured contact (queued; subject to the SMS budget).
    measure(false);
    smsQueue(enabledMask(), SMS_STATUS);
    commit();
  } else if (cmd == "STATUS MAIL" || cmd == "STATUS ALL") {
    measure(false);
    mailQueue(cmd == "STATUS ALL" ? enabledMask() : 1 << i, MAIL_STATUS);
    commit();
  } else if (cmd == "GET SETTINGS") {
    mailQueue(1 << i, MAIL_SETTINGS);
    commit();
  } else if (cmd.startsWith("GET ")) {
    String key = cmd.substring(4), v = getSetting(saved, key);
    reply(i, v.length() ? key + "=" + v : String(TXT_ANTWORT_UNBEKANNT_EINST));
  } else if (cmd == "VALIDATE") {
    String text;
    Settings tmp{};
    reply(i, readText(SETTINGS_PATH, text) && parseSettings(text, tmp) ? TXT_ANTWORT_KONFIG_OK
                                                                       : TXT_ANTWORT_KONFIG_FEHLT);
  } else if (cmd.startsWith("SET ")) {
    int p = cmd.indexOf(' ', 4);
    Settings a = saved;
    if (p < 0 || !changeSetting(a, cmd.substring(4, p), cmd.substring(p + 1))) {
      reply(i, TXT_ANTWORT_SET_FEHLER);
      return;
    }
    if (!replaceText(SETTINGS_PATH, settingsJson(a))) {
      reply(i, TXT_ANTWORT_SD_FEHLER);
      return;
    }
    saved = a;
    ++st.revision;
    mailQueue(1 << i, MAIL_SETTINGS);
    commit(true);
    reply(i, TXT_ANTWORT_SET_OK);
  } else if (cmd == "RESET" || cmd == "REBOOT") {
    st.recoveryMode = false;
    st.bootFailures = 0;
    if (cmd == "RESET") {
      // A durable reset intent in NVS covers a failed SD write; a successful SD write of the
      // defaults covers a failed NVS. Only if neither store is writable do we run on defaults
      // without restarting, and say so instead of claiming success.
      bool intent = setResetIntent(true);
      bool sdDefaults = replaceText(SETTINGS_PATH, settingsJson(DEFAULT_SETTINGS));
      if (sdDefaults) {
        saved = DEFAULT_SETTINGS;
        if (intent && setResetIntent(false)) intent = false;
      }
      st.resetIntent = intent;
      if (!intent && !sdDefaults) {
        cfg = DEFAULT_SETTINGS;
        st.active = cfg;
        st.activeValid = true;
        st.recoveryMode = true;
        commit(true);
        reply(i, TXT_ANTWORT_RESET_FEHLER);
        return;
      }
    }
    mailQueue(1 << i, MAIL_BOOT | MAIL_SETTINGS);
    commit(true);
    reply(i, cmd == "RESET" ? TXT_ANTWORT_RESET
                            : TXT_ANTWORT_REBOOT);
    hangup();
    modemOff();
    ESP.restart();
  } else if (cmd == "NETWORK" || cmd == "NETZ" || cmd == "MODEM") {
    reply(i, netInfo());
  } else if (cmd == "STORAGE" || cmd == "SPEICHER") {
    reply(i, String("SD: ") + (sdOK ? "OK" : "Fehler") + " NVS: " + (nvsOK ? "OK" : "Fehler"));
  } else if (cmd == "RESET MODEM") {
    reply(i, TXT_ANTWORT_MODEM);
    modemOff();
    modemOn = false;
    st.nextPoll = now() + 5;
  } else if (cmd == "TEST STROM" || cmd == "TEST STROMAUSFALL" || cmd == "TEST TEMP" || cmd == "TEST TEMPERATUR") {
    if (!startTest(cmd.startsWith("TEST STROM"))) reply(i, TXT_ANTWORT_TEST_NEIN);
  } else if (cmd == "STOP") {
    reply(i, stopCalls() ? TXT_ANTWORT_STOP : (lastRoundEnd && now() - lastRoundEnd < 900 ? TXT_ANTWORT_STOP_SCHON : TXT_ANTWORT_STOP_NICHTS));
  } else if (cmd == "USER" || cmd.startsWith("USER ")) {
    reply(i, userCommand(i, raw));
  } else if (cmd == "GUTHABEN") {
    reply(i, queryBalance() ? String(st.balance) : String(TXT_ANTWORT_GUTHABEN_FEHLER));
  } else if (cmd == "HELP") {
    reply(i, HELP_TEXT);
  } else
    reply(i, String(TXT_ANTWORT_UNBEKANNT) + " \"" + cmd.substring(0, 20) + "\". " + TXT_ANTWORT_BEISPIELE);
}
// a call from a known contact counts as a status request: rejected, then a STATUS SMS back
// (at most once per 2 minutes per contact). Other numbers are only rejected.
static String lastDigits(const String &s) {
  String d;
  for (unsigned k = 0; k < s.length(); ++k)
    if (s[k] >= '0' && s[k] <= '9') d += s[k];
  return d.length() > 9 ? d.substring(d.length() - 9) : d;
}
static void handleIncoming(const String &n) {
  if (!n.length()) return;
  static uint64_t lastAnswer[4] = {};
  String d = lastDigits(n);
  for (unsigned i = 0; i < 4; ++i)
    if (enabled(i) && d.length() == 9 && d == lastDigits(users[i].phone)) {
      log("Anruf von Kontakt " + String(i + 1) + " abgewiesen: Status per SMS");
      if (lastAnswer[i] && now() - lastAnswer[i] < 120) return;
      lastAnswer[i] = now();
      delay(2000); // modem settles after the rejected call
      measure(false);
      reply(i, statusSMS(0, !isDebug(i)));
      return;
    }
  log("Eingehender Anruf abgewiesen: " + n);
}
static void rejectIncoming() {
  handleIncoming(modemRejectIncoming());
}
static void pollSMS() {
  if (calling || now() < quietUntil || now() < st.nextMobile || now() < st.nextPoll) return;
  // during a call round SMS are checked as often as on mains, so STOP works quickly on battery too.
  // also in the first OUTAGE_AWAKE_MIN minutes of an outage (ESP and modem are awake anyway).
  bool outageAwake = st.outage && now() - st.outageStart < cfg.OUTAGE_AWAKE_MIN * 60ULL;
  st.nextPoll = now() + ((st.supply == 1 || st.callCauses || outageAwake) ? cfg.SMS_POLL_MAINS_S
                                        : ((st.reading.flags & 1) && st.reading.gaugeMv < BATTERY_STOP_MV
                                               ? max((int)(cfg.SMS_POLL_BATTERY_S * stretch()), 1800)
                                               : (int)(cfg.SMS_POLL_BATTERY_S * stretch())));
  bool fresh = !modemOn;
  if (!ensureMobile()) return;
  rejectIncoming();
  syncFromModem();
  prepareAudio();
  if (st.mobileOffline) {
    smsQueue(cfg.CRITICAL_MASK, SMS_NET_BACK);
    commit();
    return;
  }
  Inbound m;
  bool have = readSMS(m);
  pollBeforeDial = false;
  if (!have && fresh && st.supply != 1) {
    // the modem was unpowered; the network delivers waiting SMS a few seconds after registration.
    for (int k = 0; k < 4 && !have; ++k) {
      delay(2500);
      feedWatchdog();
      have = readSMS(m);
    }
  }
  for (int n = 0; n < 1 && have; ++n) {
    int i = senderIndex(m.sender);
    if (!deleteSMS(m.index)) break;
    if (i < 0) continue;
    if (lastReadCommand[i] && now() - lastReadCommand[i] < 5) continue;
    lastReadCommand[i] = now();
    command(i, m.body);
    if (!modemOn) break;
  }
}
static void serialCommand(String raw) {
  String x = normalizeCommand(raw);
  if (!x.length()) return;
  Serial.println("> " + x);
  if (x == "STATUS")
    Serial.println(detail());
  else if (x == "SETTINGS")
    Serial.println(settingsJson(saved));
  else if (x == "WLAN" || x == "WIFI")
    Serial.println(wifiTest());
  else if (x == "SENSOREN" || x == "SENSORS")
    Serial.println(oneWireReport());
  else if (x == "MODEM") {
    // Bench diagnostic: ignore the mobile backoff, try to register now and show SIM/network state.
    Serial.println("Modem-Test laeuft, bitte bis zu " + String(cfg.MODEM_REGISTER_S) + " s warten...");
    st.nextMobile = 0;
    bool okReg = ensureMobile();
    if (okReg) mobileSuccess();
    Serial.println(modemDiagnose());
    Serial.println(okReg ? "Ergebnis: registriert, SMS moeglich." : "Ergebnis: NICHT registriert.");
  } else if (x.startsWith("AT")) {
    // Local serial only: raw AT command for modem bring-up (never available by SMS).
    String atCmd = raw;
    atCmd.trim();
    Serial.println(modemRaw(atCmd));
  } else if (x == "TEST STROM" || x == "TEST STROMAUSFALL" || x == "TEST TEMP" || x == "TEST TEMPERATUR") {
    Serial.println(startTest(x.startsWith("TEST STROM")) ? "Test laeuft: SMS an alle, danach Anrufrunde mit Ansage."
                                                         : String(TXT_ANTWORT_TEST_NEIN));
  } else if (x == "STOP") {
    Serial.println(stopCalls() ? TXT_ANTWORT_STOP : (lastRoundEnd && now() - lastRoundEnd < 900 ? TXT_ANTWORT_STOP_SCHON : TXT_ANTWORT_STOP_NICHTS));
  } else if (x == "REBOOT") {
    st.recoveryMode = false;
    st.bootFailures = 0;
    commit(true);
    ESP.restart();
  } else if (ENABLE_LOCAL_TEST_INPUT && x.startsWith("TEST TEMP ")) {
    float a, b, c;
    if (sscanf(x.c_str() + 10, "%f %f %f", &a, &b, &c) == 3 && isfinite(a) && isfinite(b) && isfinite(c) &&
        a >= -40 && a <= 80 && b >= -55 && b <= 125 && c >= -55 && c <= 125) {
      testOverride = true;
      testAir = lroundf(a * 100);
      testW1 = lroundf(b * 100);
      testW5 = lroundf(c * 100);
      st.nextSample = now();
      Serial.println("Testwerte aktiv.");
    } else
      Serial.println("Format: TEST TEMP <Luft> <Ext1> <Ext2>, z.B. TEST TEMP 7.9 14 14");
  } else if (ENABLE_LOCAL_TEST_INPUT && x == "TEST OFF") {
    testOverride = false;
    st.nextSample = now();
    Serial.println("Testwerte aus.");
  } else
    Serial.println(String("Befehle: STATUS | SETTINGS | SENSOREN | WLAN | MODEM | AT... | TEST STROM | TEST TEMP | STOP | REBOOT") +
                   (ENABLE_LOCAL_TEST_INPUT ? " | TEST TEMP a w1 w5 | TEST OFF" : ""));
}
// Accepts any line ending (LF, CR, CR+LF) and also "No line ending": a command is taken once the
// input has been idle for 300 ms.
static void serialCommands() {
  static uint32_t lastByte = 0;
  while (Serial.available()) {
    char c = Serial.read();
    lastByte = millis();
    if (c == '\r' || c == '\n') {
      String line = serialLine;
      serialLine = "";
      serialCommand(line);
      continue;
    }
    if (serialLine.length() < 200) serialLine += c;
  }
  if (serialLine.length() && millis() - lastByte > 300) {
    String line = serialLine;
    serialLine = "";
    serialCommand(line);
  }
}
// alarm SMS that cannot go out (mobile network down) are sent by mail as well, once per alarm.
static void alarmMailFallback() {
  bool changed = false;
  for (unsigned i = 0; i < 4; ++i) {
    uint32_t keep = st.smsMailed[i] & st.sms[i];
    if (keep != st.smsMailed[i]) {
      st.smsMailed[i] = keep;
      changed = true;
    }
    if (!st.mobileOffline || !enabled(i)) continue;
    uint32_t pend = st.sms[i] & SMS_ALARM_BITS & ~st.smsMailed[i];
    if (!pend) continue;
    mailQueue(1 << i, MAIL_ALARM);
    st.smsMailed[i] |= pend;
    log("SMS Kontakt " + String(i + 1) + " nicht moeglich (Mobilfunk): Meldung per E-Mail");
    changed = true;
  }
  if (changed) commit();
}
// mobile network down for CHANNEL_ALERT_H hours -> info mail (the "back" mail is in mobileSuccess).
static void mobileWatch() {
  if (!st.mobileOffline || !st.mobileDownSince || st.mobileNotified) return;
  if (now() - st.mobileDownSince < cfg.CHANNEL_ALERT_H * 3600ULL) return;
  st.mobileNotified = true;
  for (auto &b : st.mail)
    b &= ~MAIL_MOBILE_OK;
  mailQueue(enabledMask(), MAIL_MOBILE_DOWN);
  log("Mobilfunk seit " + String(cfg.CHANNEL_ALERT_H) + " h gestoert: Hinweis-Mail");
  commit(true);
}
static bool localNow(struct tm &tm, uint32_t &date) {
  time_t t = time(nullptr);
  if (!plausibleTime(t)) return false;
  localtime_r(&t, &tm);
  date = (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
  return true;
}
// check SMS (status) to MONTHLY_MASK on CHECK_SMS_DAY of the months in CHECK_SMS_MONTHS and on
// CHECK_SMS_EXTRA (MMDD), from CHECK_SMS_HOUR on, once per day.
static void checkSms() {
  struct tm tm {};
  uint32_t date;
  if (!localNow(tm, date) || st.lastCheckSms == date || tm.tm_hour < cfg.CHECK_SMS_HOUR) return;
  bool due = (((cfg.CHECK_SMS_MONTHS >> tm.tm_mon) & 1) && tm.tm_mday == cfg.CHECK_SMS_DAY) ||
             (cfg.CHECK_SMS_EXTRA && (tm.tm_mon + 1) * 100 + tm.tm_mday == cfg.CHECK_SMS_EXTRA);
  // in all other months a check SMS only to DEBUG contacts, so the prepaid SIM is used at least
  // monthly (Vodafone CallYa may be cancelled after 90 days without use).
  uint8_t mask = cfg.MONTHLY_MASK;
  if (!due) {
    if (tm.tm_mday != cfg.CHECK_SMS_DAY) return;
    mask = 0;
    for (unsigned i = 0; i < 4; ++i)
      if (enabled(i) && isDebug(i)) mask |= 1 << i;
    if (!mask) mask = cfg.MONTHLY_MASK;
  }
  st.lastCheckSms = date;
  smsQueue(mask, SMS_CHECK);
  log(due ? "Kontroll-SMS eingeplant" : "Kontroll-SMS (nur DEBUG, SIM aktiv halten) eingeplant");
  commit(true);
}
// planned weekly restart of ESP and modem (RESTART_WEEKDAY, RESTART_HOUR), only on mains and when
// nothing is going on. No startup mail; afterwards a modem self-test that mails only on failure.
static void weeklyRestart() {
  if (cfg.RESTART_WEEKDAY > 6 || st.supply != 1 || st.outage || calling || st.callCauses || st.powerLevel ||
      st.tempLevel || now() - st.healthySince < 3600)
    return;
  struct tm tm {};
  uint32_t date;
  if (!localNow(tm, date) || tm.tm_wday != cfg.RESTART_WEEKDAY || tm.tm_hour != cfg.RESTART_HOUR ||
      st.lastWeeklyRestart == date)
    return;
  for (unsigned i = 0; i < 4; ++i)
    if (st.sms[i] && enabled(i)) return; // SMS still to send
  st.lastWeeklyRestart = date;
  st.plannedRestart = true;
  st.selfTestPending = true;
  log("Geplanter woechentlicher Neustart (ESP + Modem)");
  commit(true);
  hangup();
  modemOff();
  storageClose();
  delay(200);
  ESP.restart();
}
static void selfTest() {
  if (!st.selfTestPending || calling || st.supply != 1 || now() - st.healthySince < 60) return;
  st.selfTestPending = false;
  st.nextMobile = 0;
  bool okReg = ensureMobile();
  if (okReg) mobileSuccess();
  selfTestReport = modemDiagnose();
  String csq = modemSignal();
  csq.replace("\r", " ");
  csq.replace("\n", " ");
  csq.trim();
  log(String("Modem-Selbsttest nach Neustart: ") + (okReg ? "OK" : "FEHLER") + " (" + csq + ")");
  if (!okReg) mailQueue(enabledMask(), MAIL_SELFTEST);
  commit();
}
// quick power check every POWER_FAST_MS on mains and in the first OUTAGE_AWAKE_MIN minutes of an
// outage (short outages are detected from about 0.5 s; a hit is confirmed by the normal check).
static bool fastMode() {
  return st.supply == 1 || (st.outage && now() - st.outageStart < cfg.OUTAGE_AWAKE_MIN * 60ULL);
}
static void powerTasks() {
  if (now() >= st.nextPower || (fastRecheck && millis() - fastRecheckAt >= (uint32_t)cfg.POWER_FAST_MS)) {
    fastRecheck = false;
    powerCheck();
    lastFastMs = millis();
    return;
  }
  if (!fastMode() || millis() - lastFastMs < (uint32_t)cfg.POWER_FAST_MS) return;
  lastFastMs = millis();
  Supply q = classifySupply(readHeaderMvQuick(), lastVbatMv());
  if (q != Supply::Unknown && ((uint8_t)q != st.supply || q != candidate)) powerCheck();
}
// RAM safety net. On mains the ESP runs for weeks without a restart and the code uses many
// dynamic Strings; if free RAM or the largest free block gets too small (fragmentation), restart in a
// quiet moment. All state is in RTC/NVS/SD, so nothing is lost. DEBUG lines log RAM=free/min/largest block.
static void checkHeap() {
  static uint32_t lastCheck = 0;
  if (millis() - lastCheck < 60000) return;
  lastCheck = millis();
  uint32_t freeB = ESP.getFreeHeap(), block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (freeB >= 40000 && block >= 30000) return; // TLS mail needs a large contiguous block
  if (calling) return; // never during a call sequence step
  log("Neustart wegen wenig RAM (frei " + String(freeB) + " B, groesster Block " + String(block) + " B)");
  commit(true);
  storageClose();
  delay(200);
  ESP.restart();
}
static void sleepIfBattery() {
  // stay awake during a call round (no modem restart between the calls).
  if (st.supply == 1 || calling || st.callCauses || candidate == Supply::External || fastRecheck) return;
  // stay awake in the first OUTAGE_AWAKE_MIN minutes of an outage (most outages are short).
  if (st.outage && now() - st.outageStart < cfg.OUTAGE_AWAKE_MIN * 60ULL) return;
  uint64_t n = now(), due = st.nextPower;
  auto earlier = [&](uint64_t t) {
    if (t > n && t < due) due = t;
  };
  earlier(st.nextSample);
  earlier(st.nextPoll);
  earlier(st.nextMobile);
  earlier(st.nextSmsTry);
  earlier(st.nextCall);
  earlier(st.nextRotate);
  if (st.outage) {
    if (!st.powerLevel) earlier(st.outageStart + cfg.POWER_SMS_MIN * 60ULL);
    if (st.powerLevel < 2)
      earlier(st.outageStart + cfg.POWER_CALL_MIN * 60ULL);
    else
      earlier(st.nextReminder);
  }
  for (unsigned i = 0; i < 4; ++i)
    if (st.mail[i]) earlier(st.mailDue[i]);
  if (due <= n + 2) return;
  uint32_t secs = (uint32_t)min((uint64_t)batteryCheckS(), due - n);
  if (secs < 2) return;
  wifiStop();
  // the modem is unpowered during sleep (GPIO21, DIP "4G" OFF), unless a call sequence or an SMS
  // that can be sent now needs it again within seconds.
  bool needModem = st.callCauses && !st.mobileOffline;
  for (unsigned i = 0; i < 4 && !needModem; ++i)
    if (st.sms[i] && enabled(i) && !st.mobileOffline && st.smsBudget < 100) needModem = true;
  if (needModem)
    modemKeep();
  else
    modemOff();
  modemOn = false;
  tick();
  retainRTC(secs);
  storageClose();
  Serial.printf("[SLEEP] %lu s\n", (unsigned long)secs);
  Serial.flush();
  esp_sleep_enable_timer_wakeup((uint64_t)secs * 1000000ULL);
  esp_deep_sleep_start();
}
void monitorSetup() {
  Serial.begin(115200);
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
  tzset();
  bool deep = esp_reset_reason() == ESP_RST_DEEPSLEEP;
  storageInitNVS();
  loadUsers();
  storageMount();
  bool recovered = restoreState(deep);
  bootUs = esp_timer_get_time();
  base = st.now + (deep ? st.sleep : 0);
  if (!deep && recovered && st.epoch >= 1767225600 && time(nullptr) >= st.epoch)
    base += time(nullptr) - st.epoch;
  st.sleep = 0;
  ++st.bootCount;
  unknownBoot = !recovered;
  if (!deep && recovered && st.outage && (time(nullptr) < 1767225600 || time(nullptr) < st.epoch))
    st.unknownOutage = true;
  st.resetIntent = st.resetIntent || getResetIntent();
  wifiKnownDown = st.wifiProbe == 2;
  if (!deep) {
    if (recovered && esp_reset_reason() != ESP_RST_SW && esp_reset_reason() != ESP_RST_POWERON) {
      if (st.bootFailures < 255) ++st.bootFailures;
    } else if (!recovered)
      st.bootFailures = 0;
    st.healthySince = now();
    if (st.bootFailures >= 3) st.recoveryMode = true;
  }
  loadSettings();
  if (deep && st.activeValid && validSettings(st.active) && !st.resetIntent) cfg = st.active;
  if (st.recoveryMode) {
    cfg = DEFAULT_SETTINGS;
    if (!deep) mailQueue(enabledMask(), MAIL_FAULT);
  }
  st.active = cfg;
  st.activeValid = true;
  initSensors();
  modemInit();
  if (!recovered) {
    st.supply = 0;
    st.unknownOutage = true;
    mailQueue(enabledMask(), MAIL_BOOT);
  }
  if (!deep) {
    st.nextPower = st.nextSample = st.nextPoll = now();
    if (recovered && st.callDoneCauses) {
      st.callCauses &= ~st.callDoneCauses;
      if (!st.callCauses) st.callAttempts = 0;
    }
  }
#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t wc{};
  wc.timeout_ms = 180000;
  wc.idle_core_mask = 0;
  wc.trigger_panic = true;
  // The Arduino core usually starts the TWDT already: reconfigure it first, init only if it is not running
  // (avoids the harmless "TWDT already initialized" error line at boot).
  esp_err_t e = esp_task_wdt_reconfigure(&wc);
  if (e == ESP_ERR_INVALID_STATE) e = esp_task_wdt_init(&wc);
  if (e == ESP_OK) {
    e = esp_task_wdt_add(nullptr);
    wdtActive = e == ESP_OK || esp_task_wdt_status(nullptr) == ESP_OK;
  }
#else
  esp_task_wdt_init(180, true);
  wdtActive = esp_task_wdt_add(nullptr) == ESP_OK;
#endif
  Serial.println("LTE Power Temp Monitor - open-source firmware by 113hash - https://113hash.com");
  Serial.printf("Power Temp Monitor V1.0.0 | SD=%d NVS=%d config=%d WDT=%d users=%u\n", sdOK, nvsOK, configOK, wdtActive,
                enabledMask());
  if (!configOK && !deep) mailQueue(enabledMask(), MAIL_FAULT);
  if (settingsMigrated) log("Einstellungen aktualisiert");
  if (!deep && st.plannedRestart) {
    st.plannedRestart = false;
    log("Neustart nach Plan (woechentlich), keine Start-Mail");
  }
  if (!deep) {
    // Startup grace: send boot/fault mails only after 1 min, when the sensors have
    // settled, so the startup mail shows real readings instead of start-up errors.
    Serial.println(oneWireReport());
    for (unsigned i = 0; i < 4; ++i)
      if (st.mail[i] && st.mailDue[i] < now() + STARTUP_MAIL_DELAY_S) st.mailDue[i] = now() + STARTUP_MAIL_DELAY_S;
    commit(true);
  }
}
void monitorLoop() {
  feedWatchdog();
  tick();
  if (st.bootFailures && now() - st.healthySince >= 120) {
    st.bootFailures = 0;
    commit();
  }
  serialCommands();
  if (!sdOK && now() >= st.nextMount) {
    st.nextMount = now() + 300;
    if (storageMount()) {
      if (st.resetIntent) {
        if (replaceText(SETTINGS_PATH, settingsJson(DEFAULT_SETTINGS)) && setResetIntent(false)) {
          st.resetIntent = false;
          commit(true);
        }
      } else if (!configOK) {
        String t;
        Settings a{};
        if (readText(SETTINGS_PATH, t) && parseSettings(t, a)) {
          saved = a;
          configOK = true;
        } else {
          saved = DEFAULT_SETTINGS;
          configOK = replaceText(SETTINGS_PATH, settingsJson(saved));
        }
      }
    }
  }
  powerTasks();
  if (now() >= st.nextSample) measure(true);
  powerAlarms();
  if (calling)
    processCalls();
  else {
    bool sent = processSmsQueue();
    if (!sent) {
      processCalls();
      if (!calling) {
        pollSMS();
        bool mailed = processMail();
        if (!mailed && st.supply == 1 && (now() >= st.nextSync || now() >= st.nextWifiProbe)) {
          // hourly Wi-Fi probe on mains (12 h notice), time sync daily.
          st.nextWifiProbe = now() + 3600;
          bool up = wifiConnect(10000);
          if (up && now() >= st.nextSync) {
            st.nextSync = now() + 86400;
            if (!plausibleTime(time(nullptr)) || time(nullptr) - lastTimeSync() > 86400) syncTime(); // fallback only
          }
          wifiStop();
          noteWifi(up);
        }
      }
    }
  }
  static uint32_t lastMinute = 0;
  static bool minuteRan = false; // also right after each wake from deep sleep
  if (!minuteRan || millis() - lastMinute >= 30000) {
    minuteRan = true;
    lastMinute = millis();
    alarmMailFallback();
    mobileWatch();
    checkSms();
    if (!calling) selfTest();
    if (!calling && st.supply == 1 && modemOn && !st.mobileOffline && esp_timer_get_time() - bootUs > 600000000LL && plausibleTime(time(nullptr)) &&
        (!st.balanceTime || time(nullptr) - st.balanceTime > 7 * 86400)) {
      if (!queryBalance()) st.balanceTime = time(nullptr) - 6 * 86400; // retry in a day
    }
    if (!calling) weeklyRestart();
  }
  checkHeap();
  if (sdOK && now() >= st.nextRotate) {
    st.nextRotate = now() + 3600; // hourly (was 10 min)
    for (auto &m : st.deferred)
      if (m.id && saveMonth(m)) {
        m = Month{};
        commit();
      }
    // the cleanup scans up to ~11000 files, so only once a day and only on mains (not on battery).
    static uint64_t nextCleanup = 0;
    if (st.supply == 1 && now() >= nextCleanup) {
      nextCleanup = now() + 86400;
      rotateLogs(cfg.LOG_LIMIT_MB, cfg.DATA_RETENTION_DAYS, cfg.DEBUG_RETENTION_DAYS);
    }
  }
  sleepIfBattery();
  delay(100);
}
