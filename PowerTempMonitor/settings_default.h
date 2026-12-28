#pragma once
// Single in-house reset reference. Edit before upload, not at runtime.
// X(name, default, minimum, maximum), integers; temperatures in tenths of a degree C.
// POWER_FAST_MS quick power check on mains and in the first OUTAGE_AWAKE_MIN minutes of an outage.
// REMINDER_MAX_DAY: reminder SMS per 24 h. CHANNEL_ALERT_H: Wi-Fi/mobile down this long -> notice on the
// other channel. CHECK_SMS_MONTHS: bit0 = January ... bit11 = December (3079 = Nov-Mar), sent on
// CHECK_SMS_DAY at CHECK_SMS_HOUR; CHECK_SMS_EXTRA = extra date MMDD (710 = 10 July, 0 = off).
// STRETCH_START_H / STRETCH_MAX: in a long outage the modem SMS poll interval doubles after 12 h, 24 h,
// 48 h ... up to x STRETCH_MAX (15 min -> 2 h); sampling and the power check stretch up to x4.
// TEMP_ALARM_SENSORS: which sensors trigger temperature alarms, sum of 1 = inside (board, with humidity),
// 2 = sensor 1, 4 = sensor 2; the lowest selected value counts. Default 1 (inside only, as before).
// 10 years of data, 1 year of debug logs, log quota 16 GB (32 GB card); files in one folder per year.
// RESTART_WEEKDAY: planned weekly restart, 0 = Sunday ... 6 = Saturday, 7 = off; at RESTART_HOUR.
#define SETTINGS_FIELDS(X)                                                                                   \
  X(SAMPLE_MAINS_S, 300, 30, 3600)                                                                           \
  X(SAMPLE_BATTERY_S, 300, 30, 3600)                                                                         \
  X(SAMPLE_OFFLINE_S, 600, 30, 3600)                                                                         \
  X(POWER_CHECK_MAINS_S, 2, 1, 10)                                                                           \
  X(POWER_CHECK_BATTERY_S, 60, 5, 120)                                                                       \
  X(POWER_SMS_MIN, 10, 1, 120)                                                                               \
  X(POWER_CALL_MIN, 60, 2, 1440)                                                                             \
  X(POWER_REMINDER_MIN, 120, 10, 1440)                                                                       \
  X(POWER_RESTORE_S, 10, 1, 60)                                                                              \
  X(AIR_TMIN1_X10, 130, -400, 800)                                                                           \
  X(AIR_TMIN2_X10, 110, -400, 800)                                                                           \
  X(AIR_TMIN3_X10, 80, -400, 800)                                                                            \
  X(WATER_CALL_VETO_X10, 150, -550, 1250)                                                                    \
  X(HYSTERESIS_X10, 5, 1, 50)                                                                                \
  X(CONFIRM_SAMPLES, 2, 1, 3)                                                                                \
  X(SMS_POLL_MAINS_S, 10, 5, 60)                                                                             \
  X(SMS_POLL_BATTERY_S, 900, 60, 3600)                                                                       \
  X(MAIL_RETRY_MIN, 5, 1, 60)                                                                                \
  X(MONTH_REPORT_HOUR, 8, 0, 23)                                                                             \
  X(REMINDER_MASK, 15, 1, 15)                                                                                \
  X(CRITICAL_MASK, 15, 1, 15)                                                                                \
  X(CALL_MASK, 15, 1, 15)                                                                                    \
  X(MONTHLY_MASK, 15, 1, 15)                                                                                 \
  X(CALL_RING_S, 25, 10, 45)                                                                                 \
  X(CALL_PAUSE_S, 15, 5, 120)                                                                                \
  X(MODEM_REGISTER_S, 60, 15, 90)                                                                            \
  X(LOG_LEVEL, 3, 0, 3)                                                                                      \
  X(LOG_LIMIT_MB, 16000, 5, 60000)                                                                           \
  X(DATA_RETENTION_DAYS, 3650, 1, 3660)                                                                        \
  X(DEBUG_RETENTION_DAYS, 365, 1, 3660)                                                                     \
  X(LOW_BATT_PCT, 20, 5, 60)                                                                                 \
  X(CRIT_BATT_PCT, 10, 3, 40)                                                                                \
  X(POWER_FAST_MS, 200, 50, 2000)                                                                            \
  X(OUTAGE_AWAKE_MIN, 5, 0, 60)                                                                              \
  X(REMINDER_MAX_DAY, 10, 1, 48)                                                                             \
  X(CHANNEL_ALERT_H, 12, 1, 168)                                                                             \
  X(CHECK_SMS_MONTHS, 3079, 0, 4095)                                                                         \
  X(CHECK_SMS_DAY, 1, 1, 28)                                                                                 \
  X(CHECK_SMS_HOUR, 10, 0, 23)                                                                               \
  X(CHECK_SMS_EXTRA, 710, 0, 1231)                                                                           \
  X(RESTART_WEEKDAY, 0, 0, 7)                                                                                \
  X(RESTART_HOUR, 3, 0, 23)                                                                                  \
  X(STRETCH_START_H, 12, 1, 168)                                                                             \
  X(STRETCH_MAX, 8, 1, 16)                                                                                   \
  X(TEMP_ALARM_SENSORS, 1, 1, 7)
struct Settings {
#define DECL(n, d, l, h) int32_t n = d;
  SETTINGS_FIELDS(DECL)
#undef DECL
};
constexpr Settings DEFAULT_SETTINGS{};
// Test injection via local serial only, off in shipping firmware. Enable intentionally for bench test.
constexpr bool ENABLE_LOCAL_TEST_INPUT = false;
