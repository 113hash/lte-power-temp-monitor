#include "state.h"
#include "config_hardware.h"
#include "watchdog.h"
#include <SD_MMC.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <time.h>
#include <stddef.h>
State st{};
bool sdOK = false, nvsOK = false;
static nvs_handle_t nh;
static bool nvsOpen = false;
RTC_DATA_ATTR State rtc{};
static uint32_t hash(const void *ptr, size_t n) {
  auto p = (const uint8_t *)ptr;
  uint32_t h = 2166136261u;
  while (n--) {
    h ^= *p++;
    h *= 16777619u;
  }
  return h;
}
static bool valid(const State &s) {
  return s.magic == STATE_MAGIC && s.crc == hash(&s, offsetof(State, crc)) && s.supply <= 2 &&
         s.powerLevel <= 2 && s.tempLevel <= 3 && s.callAttempts <= 8;
}
static void sdFail() {
  sdOK = false;
  ++st.sdErrors;
  Serial.println("[SD] Fehler");
}
bool storageMount() {
  if (sdOK) return true;
  SD_MMC.end();
  SD_MMC.setPins(SD_CLK, SD_CMD, SD_DATA);
  if (!SD_MMC.begin("/sdcard", true, false) || SD_MMC.cardType() == CARD_NONE) {
    sdFail();
    return false;
  }
  sdOK = true;
  for (auto p : {"/monitor", "/monitor/config", "/monitor/system", "/monitor/data", "/monitor/logs",
                 "/monitor/monthly"})
    if (!SD_MMC.exists(p) && !SD_MMC.mkdir(p)) {
      sdFail();
      return false;
    }
  return true;
}
void storageClose() {
  SD_MMC.end();
  sdOK = false;
}
void storageInitNVS() {
  esp_err_t e = nvs_open("monitor100", NVS_READWRITE, &nh);
  uint8_t migrated = 0;
  if (e == ESP_OK) {
    nvsOpen = true;
    nvsOK = true;
    nvs_get_u8(nh, "migrated", &migrated);
  }
  if (!migrated) {
    for (auto ns :
         {"overnight095", "overnight094", "overnight093", "overnight092", "overnight091", "overnight090"}) {
      nvs_handle_t h;
      if (nvs_open(ns, NVS_READONLY, &h) == ESP_OK) {
        nvs_close(h);
        if (nvs_open(ns, NVS_READWRITE, &h) != ESP_OK) continue;
        esp_err_t r = nvs_erase_all(h);
        if (r == ESP_OK) r = nvs_commit(h);
        Serial.printf("[NVS] Migration %s: %s\n", ns, esp_err_to_name(r));
        nvs_close(h);
      }
    }
  }
  if (!nvsOpen) {
    e = nvs_open("monitor100", NVS_READWRITE, &nh);
    nvsOpen = e == ESP_OK;
    nvsOK = nvsOpen;
  }
  if (!nvsOpen) {
    ++st.nvsErrors;
    Serial.printf("[NVS] %s\n", esp_err_to_name(e));
    return;
  }
  if (!migrated) {
    e = nvs_set_u8(nh, "migrated", 1);
    if (e == ESP_OK) e = nvs_commit(nh);
    if (e != ESP_OK) nvsOK = false;
  }
}
bool setResetIntent(bool b) {
  if (!nvsOpen) return false;
  esp_err_t e = nvs_set_u8(nh, "resetintent", b ? 1 : 0);
  if (e == ESP_OK) e = nvs_commit(nh);
  return e == ESP_OK;
}
// contacts changed by SMS (USER command), kept in NVS (survives SD wipe and normal flashing).
bool loadBlob(const char *key, void *out, size_t n) {
  size_t len = n;
  return nvsOpen && nvs_get_blob(nh, key, out, &len) == ESP_OK && len == n;
}
bool saveBlob(const char *key, const void *in, size_t n) {
  if (!nvsOpen) return false;
  esp_err_t e = nvs_set_blob(nh, key, in, n);
  if (e == ESP_OK) e = nvs_commit(nh);
  return e == ESP_OK;
}
bool eraseBlob(const char *key) {
  if (!nvsOpen) return false;
  esp_err_t e = nvs_erase_key(nh, key);
  if (e == ESP_OK || e == ESP_ERR_NVS_NOT_FOUND) e = nvs_commit(nh);
  return e == ESP_OK;
}
bool getResetIntent() {
  uint8_t b = 0;
  return nvsOpen && nvs_get_u8(nh, "resetintent", &b) == ESP_OK && b;
}
static bool readBin(const char *p, void *out, size_t n) {
  if (!sdOK) return false;
  File f = SD_MMC.open(p, FILE_READ);
  if (!f || f.size() != n) {
    f.close();
    return false;
  }
  bool ok = f.read((uint8_t *)out, n) == n;
  f.close();
  return ok;
}
static bool writeBin(const char *p, const void *in, size_t n) {
  if (!sdOK) return false;
  File f = SD_MMC.open(p, FILE_WRITE);
  if (!f) {
    sdFail();
    return false;
  }
  bool ok = f.write((const uint8_t *)in, n) == n;
  f.flush();
  f.close();
  if (!ok) sdFail();
  return ok;
}
bool restoreState(bool deep) {
  State best{};
  bool got = false;
  auto offer = [&](const State &a) {
    if (valid(a) && (!got || a.serial > best.serial)) {
      best = a;
      got = true;
    }
  };
  if (deep) offer(rtc);
  for (auto p : {"/monitor/system/a.bin", "/monitor/system/b.bin"}) {
    State s{};
    if (readBin(p, &s, sizeof s)) offer(s);
  }
  if (nvsOpen) {
    State s{};
    size_t len = sizeof s;
    if (nvs_get_blob(nh, "state", &s, &len) == ESP_OK && len == sizeof s) offer(s);
  }
  if (got) st = best;
  return got;
}
bool persist(bool critical) {
  ++st.serial;
  auto seal = [] {
    st.crc = hash(&st, offsetof(State, crc));
    rtc = st;
  };
  seal();
  bool s = false, n = false;
  if (sdOK) {
    const char *path = st.serial % 2 ? "/monitor/system/a.bin" : "/monitor/system/b.bin";
    State check{};
    s = writeBin(path, &st, sizeof st) && readBin(path, &check, sizeof check) && valid(check) &&
        check.serial == st.serial;
    if (!s) sdFail();
  }
  // NVS is the independent backup store. To limit flash wear it is written only for critical
  // transitions (outage/alarm/call progress, reset, settings), every 10 min while SD is failing,
  // and otherwise at most hourly. st.lastNvs lives in State so the pacing survives deep sleep.
  uint64_t since = st.now >= st.lastNvs ? st.now - st.lastNvs : UINT64_MAX;
  if (nvsOpen && (critical || (!s && since >= 600) || since >= 3600)) {
    uint64_t previous = st.lastNvs;
    st.lastNvs = st.now;
    seal();
    esp_err_t e = nvs_set_blob(nh, "state", &st, sizeof st);
    if (e == ESP_OK) e = nvs_commit(nh);
    n = e == ESP_OK;
    nvsOK = n;
    if (!n) {
      ++st.nvsErrors;
      st.lastNvs = previous;
      seal();
      Serial.printf("[NVS] %s\n", esp_err_to_name(e));
    }
  }
  return s || n;
}
void retainRTC(uint32_t seconds) {
  st.sleep = seconds;
  st.crc = hash(&st, offsetof(State, crc));
  rtc = st;
}
bool readText(const char *p, String &out, size_t limit) {
  if (!sdOK) return false;
  File f = SD_MMC.open(p, FILE_READ);
  if (!f || f.size() > limit) {
    f.close();
    return false;
  }
  out = "";
  out.reserve(f.size());
  while (f.available() && out.length() < limit)
    out += (char)f.read();
  f.close();
  return true;
}
bool replaceText(const char *p, const String &data) {
  if (!sdOK) return false;
  String tmp = String(p) + ".tmp", old = String(p) + ".old", verify;
  if (!writeBin(tmp.c_str(), data.c_str(), data.length()) || !readText(tmp.c_str(), verify) || verify != data)
    return false;
  SD_MMC.remove(old.c_str());
  if (SD_MMC.exists(p) && !SD_MMC.rename(p, old.c_str())) return false;
  if (!SD_MMC.rename(tmp.c_str(), p)) {
    SD_MMC.rename(old.c_str(), p);
    return false;
  }
  if (!readText(p, verify) || verify != data) {
    SD_MMC.remove(p);
    SD_MMC.rename(old.c_str(), p);
    return false;
  }
  SD_MMC.remove(old.c_str());
  return true;
}
static String day() {
  time_t t = time(nullptr);
  if (t < 1767225600) return "unknown";
  struct tm tm {};
  localtime_r(&t, &tm);
  char b[12];
  strftime(b, sizeof b, "%Y%m%d", &tm);
  return b;
}
// one sub-folder per year (/monitor/data/2027/...), so no folder grows past ~1100 files in 10 years.
static void append(const String &base, const String &stem, const String &text) {
  if (!sdOK) return;
  String d = day();
  String dir = base + "/" + (d.length() == 8 ? d.substring(0, 4) : d);
  if (!SD_MMC.exists(dir) && !SD_MMC.mkdir(dir)) {
    sdFail();
    return;
  }
  String p;
  bool csv = stem == "sample";
  for (int i = 0; i < 32; ++i) {
    p = dir + "/" + stem + "_" + d + "_" + String(i) + (csv ? ".csv" : ".log");
    File old = SD_MMC.open(p, FILE_READ);
    size_t n = old ? old.size() : 0;
    old.close();
    if (n + text.length() < 256 * 1024) {
      File f = SD_MMC.open(p, FILE_APPEND);
      if (!f) {
        sdFail();
        return;
      }
      if (csv && !n)
        f.println("timestamp,air_c_x100,rh_x100,water1_c_x100,water5_c_x100,supply,header_mv,vbat_mv");
      if (f.print(text) != text.length()) sdFail();
      f.flush();
      f.close();
      return;
    }
  } // bounded file count per day; discard further debug rather than grow forever
}
void logLine(const String &s, bool debug) {
  Serial.println(s);
  append("/monitor/logs", debug ? "debug" : "event", String((unsigned long)time(nullptr)) + "," + s + "\n");
}
void logReading(const Reading &r, const String &stamp) {
  String text = stamp + "," + String(r.dhtC) + "," + String(r.humidity) + "," + String(r.shortC) + "," +
                String(r.longC) + "," + String(r.source) + "," + String(r.headerMv) + "," +
                String((r.flags & 1) ? r.gaugeMv : 0) + "\n";
  append("/monitor/data", "sample", text);
}
// quota scans only the two owned log directories, never old test runs or
// settings/state.
void rotateLogs(unsigned mb, unsigned days, unsigned debugDays) {
  if (!sdOK) return;
  String dirs[48];
  unsigned nd = 0;
  for (const char *base : {"/monitor/data", "/monitor/logs"}) {
    dirs[nd++] = base; // flat files from
    File b = SD_MMC.open(base);
    if (!b) continue;
    for (File f = b.openNextFile(); f && nd < 48; f = b.openNextFile()) {
      String name = f.name();
      bool isDir = f.isDirectory();
      f.close();
      if (name.startsWith("/")) name = name.substring(name.lastIndexOf('/') + 1);
      if (isDir) dirs[nd++] = String(base) + "/" + name;
    }
    b.close();
  }
  uint64_t bytes = 0;
  unsigned count = 0;
  String oldest;
  uint64_t oldestTime = UINT64_MAX;
  time_t now = time(nullptr);
  for (unsigned k = 0; k < nd; ++k) {
    const String &dir = dirs[k];
    File d = SD_MMC.open(dir);
    if (!d) continue;
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
      feedWatchdog();
      if (f.isDirectory()) {
        f.close();
        continue;
      }
      String name = f.name();
      if (name.startsWith("/")) name = name.substring(name.lastIndexOf('/') + 1);
      String p = dir + "/" + name;
      bool owned = name.startsWith("sample_") || name.startsWith("event_") || name.startsWith("debug_");
      if (!owned || !(name.endsWith(".log") || name.endsWith(".csv"))) {
        f.close();
        continue;
      }
      time_t ts = f.getLastWrite();
      size_t size = f.size();
      f.close();
      unsigned age = name.startsWith("debug_") ? debugDays : days;
      if (now >= 1767225600 && ts >= 1767225600 && now > ts && (uint64_t)(now - ts) > age * 86400ULL) {
        SD_MMC.remove(p.c_str());
        continue;
      }
      bytes += size;
      ++count;
      if ((uint64_t)ts < oldestTime) {
        oldestTime = ts;
        oldest = p;
      }
    }
    d.close();
  }
  uint64_t total = SD_MMC.totalBytes(), used = SD_MMC.usedBytes();
  // ~3 files per day for 10 years (sample/event per day, debug 1 year) plus spare
  if ((bytes > mb * 1048576ULL || count > 15000 || total < used + 64 * 1048576ULL) && oldest.length())
    SD_MMC.remove(oldest.c_str());
}
struct MonthFile {
  Month m;
  uint32_t crc;
};
static String monthPath(uint32_t id) {
  return "/monitor/monthly/" + String(id) + ".bin";
}
bool saveMonth(const Month &m) {
  if (!m.id) return false;
  MonthFile f{m, 0};
  f.crc = hash(&f.m, sizeof f.m);
  String p = monthPath(m.id), tmp = p + ".tmp";
  MonthFile c{};
  if (!writeBin(tmp.c_str(), &f, sizeof f) || !readBin(tmp.c_str(), &c, sizeof c) ||
      c.crc != hash(&c.m, sizeof c.m))
    return false;
  String old = p + ".old";
  SD_MMC.remove(old.c_str());
  if (SD_MMC.exists(p.c_str()) && !SD_MMC.rename(p.c_str(), old.c_str())) return false;
  if (!SD_MMC.rename(tmp.c_str(), p.c_str())) {
    SD_MMC.rename(old.c_str(), p.c_str());
    return false;
  }
  SD_MMC.remove(old.c_str());
  return true;
}
bool findMonth(unsigned user, Month &m) {
  if (!sdOK) return false;
  File d = SD_MMC.open("/monitor/monthly");
  if (!d) return false;
  bool found = false;
  uint32_t oldest = UINT32_MAX;
  String oldestPath;
  unsigned count = 0;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String name = f.name();
    if (name.startsWith("/")) name = name.substring(name.lastIndexOf('/') + 1);
    if (f.isDirectory() || !name.endsWith(".bin")) {
      f.close();
      continue;
    }
    MonthFile a{};
    bool ok = f.size() == sizeof a && f.read((uint8_t *)&a, sizeof a) == sizeof a &&
              a.crc == hash(&a.m, sizeof a.m);
    f.close();
    if (!ok) continue;
    ++count;
    if (a.m.id < oldest) {
      oldest = a.m.id;
      oldestPath = monthPath(oldest);
    }
    if ((a.m.pending & (1 << user)) && (!found || a.m.id < m.id)) {
      m = a.m;
      found = true;
    }
  }
  d.close();
  if (count > 120 && oldestPath.length()) {
    if (SD_MMC.remove(oldestPath.c_str())) ++st.monthDropped;
  }
  return found;
}
bool markMonth(Month &m, unsigned user) {
  m.pending &= ~(1 << user);
  return saveMonth(m);
}
