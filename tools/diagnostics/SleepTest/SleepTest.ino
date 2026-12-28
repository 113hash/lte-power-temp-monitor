// SleepTest - measures the board's own current draw in deep sleep (Power Temp Monitor bench test).
// Does nothing except: wake every 10 minutes, read battery voltage (MAX17048 gauge) and the 5V header,
// append one line to /sleeptest.csv on the SD card, and go back to deep sleep. No Wi-Fi, no modem.
// Set the 4G switch OFF, hub OFF, cam OFF. Start with a fully charged battery, unplug everything.
// Result: the voltage slope over 10+ hours shows the board's floor current (ESP32 deep sleep is ~0.01 mA).
#include <Wire.h>
#include <SD_MMC.h>
#include <driver/rtc_io.h>
#include <driver/gpio.h>

constexpr int GAUGE_SDA = 15, GAUGE_SCL = 16, MAINS_ADC_PIN = 2;
constexpr int SD_CLK = 5, SD_CMD = 4, SD_DATA = 6;
constexpr int MODEM_CONTROL = 21;
constexpr uint64_t SLEEP_S = 600;

RTC_DATA_ATTR uint32_t wakeCount = 0;

static int readVbatMv() {
  for (int attempt = 0; attempt < 5; ++attempt) {
    Wire.beginTransmission((uint8_t)0x36);
    Wire.write(0x02);
    if (Wire.endTransmission(true) == 0) {
      delay(2);
      if (Wire.requestFrom((uint8_t)0x36, (size_t)2, true) == 2) {
        int hi = Wire.read(), lo = Wire.read();
        int mv = (int)lroundf(((hi << 8) | lo) * 0.078125f);
        if (mv > 2500 && mv < 5000) return mv;
      }
    }
    delay(20);
  }
  return 0;
}
static int readHeaderMv() {
  analogReadMilliVolts(MAINS_ADC_PIN);
  uint32_t total = 0;
  for (int i = 0; i < 16; ++i) {
    total += analogReadMilliVolts(MAINS_ADC_PIN);
    delay(3);
  }
  return (int)((total * 2 + 8) / 16);
}
void setup() {
  uint32_t t0 = millis();
  Serial.begin(115200);
  gpio_deep_sleep_hold_dis();
  rtc_gpio_hold_dis((gpio_num_t)MODEM_CONTROL);
  Wire.begin(GAUGE_SDA, GAUGE_SCL, 100000);
  Wire.setTimeOut(50);
  int vbat = readVbatMv(), header = readHeaderMv();
  ++wakeCount;
  // minutes since the first boot of this test (wake 1 = 0 min)
  uint32_t minutes = (wakeCount - 1) * (SLEEP_S / 60);
  String line = String(wakeCount) + "," + String(minutes) + "," + String(vbat) + "," + String(header);
  Serial.println("[SLEEPTEST] wake,minutes,vbat_mv,header_mv: " + line);
  SD_MMC.setPins(SD_CLK, SD_CMD, SD_DATA);
  if (SD_MMC.begin("/sdcard", true, false)) {
    bool fresh = wakeCount == 1;
    File f = SD_MMC.open("/sleeptest.csv", fresh ? FILE_WRITE : FILE_APPEND);
    if (f) {
      if (fresh) f.println("wake,minutes,vbat_mv,header_mv");
      f.println(line);
      f.close();
    }
    SD_MMC.end();
  } else
    Serial.println("[SLEEPTEST] SD fehlt");
  // Keep the modem PWRKEY released through deep sleep, like the monitor firmware.
  pinMode(MODEM_CONTROL, OUTPUT);
  digitalWrite(MODEM_CONTROL, LOW);
  rtc_gpio_init((gpio_num_t)MODEM_CONTROL);
  rtc_gpio_set_direction((gpio_num_t)MODEM_CONTROL, RTC_GPIO_MODE_OUTPUT_ONLY);
  rtc_gpio_set_level((gpio_num_t)MODEM_CONTROL, 0);
  rtc_gpio_hold_en((gpio_num_t)MODEM_CONTROL);
  Serial.printf("[SLEEPTEST] wach %lu ms, schlafe %llu s\n", (unsigned long)(millis() - t0), SLEEP_S);
  Serial.flush();
  esp_sleep_enable_timer_wakeup(SLEEP_S * 1000000ULL);
  esp_deep_sleep_start();
}
void loop() {}
