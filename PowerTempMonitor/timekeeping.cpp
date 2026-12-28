#include "timekeeping.h"
#include <sys/time.h>
#include <string.h>
static const char *source = "keine";
static time_t lastSync = 0;
time_t utcFromCivil(int y, int m, int d, int hh, int mm, int ss) {
  // days from 1970-01-01 (proleptic Gregorian), Howard Hinnant's algorithm
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const long days = (long)era * 146097 + (long)doe - 719468;
  return (time_t)days * 86400 + hh * 3600 + mm * 60 + ss;
}
time_t buildEpoch() {
  static time_t cached = 0;
  if (cached) return cached;
  const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = {__DATE__[0], __DATE__[1], __DATE__[2], 0};
  int month = (strstr(months, mon) - months) / 3 + 1;
  int day = atoi(__DATE__ + 4), year = atoi(__DATE__ + 7);
  int hh = atoi(__TIME__), mm = atoi(__TIME__ + 3), ss = atoi(__TIME__ + 6);
  cached = utcFromCivil(year, month, day, hh, mm, ss) - 2 * 3600; // build PC local time, at most UTC+2
  return cached;
}
bool plausibleTime(time_t t) {
  return t >= buildEpoch() - 86400 && t < buildEpoch() + 30LL * 365 * 86400;
}
void noteTimeSync(const char *s) {
  source = s;
  lastSync = time(nullptr);
}
const char *timeSource() {
  return source;
}
time_t lastTimeSync() {
  return lastSync;
}
bool setSystemTime(time_t utc) {
  if (!plausibleTime(utc)) return false;
  struct timeval tv {};
  tv.tv_sec = utc;
  return settimeofday(&tv, nullptr) == 0;
}
