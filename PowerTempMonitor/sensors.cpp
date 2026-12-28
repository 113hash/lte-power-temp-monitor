#include "sensors.h"
#include "config_hardware.h"
#include <Wire.h>
#include <DHT.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <math.h>
#include <esp_system.h>
#include <esp_sleep.h>
DHT dhtSensor(DHT_PIN, DHT22);
OneWire sensorBus(ONEWIRE_PIN);
DallasTemperature dsSensors(&sensorBus);
bool i2cOK = false;
uint16_t readHeaderMv() {
  analogReadMilliVolts(MAINS_ADC_PIN); // discard first ADC conversion
  uint32_t total = 0;
  for (int i = 0; i < 16; ++i) {
    total += analogReadMilliVolts(MAINS_ADC_PIN);
    delay(3);
  }
  return (uint16_t)((total * 2 + 8) / 16);
}
// quick read (about 0.2 ms) for the 200 ms power check; a hit is confirmed with readHeaderMv.
uint16_t readHeaderMvQuick() {
  uint32_t total = 0;
  for (int i = 0; i < 4; ++i)
    total += analogReadMilliVolts(MAINS_ADC_PIN);
  return (uint16_t)((total * 2 + 2) / 4);
}
Supply classifySupply(uint16_t mv, uint16_t vbatMv) {
  if (vbatMv < 2500 || vbatMv > 5000) { // no valid battery voltage: header only
    if (mv >= MAINS_PRESENT_MV) return Supply::External;
    if (mv <= MAINS_ABSENT_MV) return Supply::Battery;
    return Supply::Unknown;
  }
  int diff = (int)mv - (int)vbatMv;
  if (mv >= EXT_MIN_MV && diff >= EXT_DIFF_MV) return Supply::External;
  if (mv < EXT_MIN_MV || diff <= BAT_DIFF_MV) return Supply::Battery;
  return Supply::Unknown;
}
uint8_t readGaugeReg(uint8_t reg, uint16_t &out) {
  out = 0;
  if (!i2cOK) return 30;
  Wire.beginTransmission((uint8_t)0x36);
  Wire.write(reg);
  uint8_t tx = Wire.endTransmission(true);
  if (tx) return tx;
  delay(2); // verified STOP-separated transaction from HardwareIsolationTest
  size_t count = Wire.requestFrom((uint8_t)0x36, (size_t)2, true);
  if (count != 2 || Wire.available() < 2) {
    int available = Wire.available();
    while (Wire.available())
      Wire.read();
    return (uint8_t)(10 + (count < 2 ? count : available));
  }
  int hi = Wire.read(), lo = Wire.read();
  if (hi < 0 || lo < 0) return 20;
  out = (uint16_t(hi) << 8) | uint16_t(lo);
  return 0;
}
void initGauge(bool recover = false) {
  if (recover) {
    Wire.end();
    delay(100);
  }
  i2cOK = Wire.begin(GAUGE_SDA, GAUGE_SCL, 100000);
  if (i2cOK) Wire.setTimeOut(50);
  Serial.printf("[I2C] %s init=%d\n", recover ? "recovery" : "boot", (int)i2cOK);
}
uint8_t probeGauge() {
  if (!i2cOK) return 30;
  Wire.beginTransmission((uint8_t)0x36);
  return Wire.endTransmission(true);
}
bool sampleGauge(Reading &r) {
  Reading best = r;
  int bestScore = -1;
  uint8_t errors[3][4], acks[3];
  memset(errors, 255, sizeof(errors));
  memset(acks, 255, sizeof(acks));
  for (uint8_t i = 1; i <= 3; ++i) {
    Reading a = r;
    a.flags &= 2;
    acks[i - 1] = probeGauge();
    uint16_t rate = 0;
    a.versionErr = readGaugeReg(0x08, a.versionRaw);
    a.voltageErr = readGaugeReg(0x02, a.voltageRaw);
    a.socErr = readGaugeReg(0x04, a.socRaw);
    a.rateErr = readGaugeReg(0x16, rate);
    a.rateRaw = (int16_t)rate;
    a.gaugeMv = (uint16_t)lroundf(a.voltageRaw * 0.078125f);
    bool identity = !a.versionErr && (a.versionRaw & 0xfff0) == 0x0010;
    bool repeated =
        !a.voltageErr && !a.socErr && !a.rateErr && a.voltageRaw == a.socRaw && a.voltageRaw == rate;
    if (!identity || repeated) {
      if (!a.versionErr && !identity) a.versionErr = 31;
      if (!a.voltageErr) a.voltageErr = 31;
      if (!a.socErr) a.socErr = 31;
      if (!a.rateErr) a.rateErr = 31;
    }
    if (!a.voltageErr && (a.gaugeMv < 2500 || a.gaugeMv > 5000)) a.voltageErr = 31;
    if (!a.voltageErr) a.flags |= 1;
    if (!a.socErr) a.flags |= 4;
    if (!a.rateErr) a.flags |= 8;
    errors[i - 1][0] = a.versionErr;
    errors[i - 1][1] = a.voltageErr;
    errors[i - 1][2] = a.socErr;
    errors[i - 1][3] = a.rateErr;
    Serial.printf("[GAUGE] attempt=%u ack=%u ver=0x%04X/%u vc=0x%04X/%u soc=0x%04X/%u rate=0x%04X/%u\n", i,
                  acks[i - 1], a.versionRaw, a.versionErr, a.voltageRaw, a.voltageErr, a.socRaw, a.socErr,
                  rate, a.rateErr);
    // Prefer valid voltage, then independent SOC/rate. On ties retain latest attempt.
    int score = ((a.flags & 1) ? 4 : 0) + ((a.flags & 4) ? 1 : 0) + ((a.flags & 8) ? 1 : 0);
    if (score >= bestScore) {
      best = a;
      bestScore = score;
    }
    r = best;
    r.attempts = i;
    if (score == 6) break;
    if (i < 3) {
      delay(50);
      if (i == 2 || !i2cOK) initGauge(true);
    }
  }
  memcpy(r.attemptErrors, errors, sizeof(errors));
  memcpy(r.ackErrors, acks, sizeof(acks));
  if (!(r.flags & 1))
    Serial.println("[WARN] Gauge voltage unavailable/invalid; monitoring continues");
  else if ((r.source == (uint8_t)Supply::Battery && r.gaugeMv < BATTERY_STOP_MV) || r.gaugeMv > VBAT_HIGH_MV)
    Serial.printf("[WARN] VBAT rail %u mV outside diagnostic range; monitoring continues\n", r.gaugeMv);
  return (r.flags & 1) != 0;
}
int16_t scaledValue(float v, float low, float high) {
  if (!isfinite(v) || v < low || v > high) return NA_TEMP;
  return (int16_t)lroundf(v * 100);
}
void sampleTemperatures(Reading &r) {
  dhtSensor.begin();
  dsSensors.begin();
  if (dsSensors.getDeviceCount() < 2) {
    delay(250);
    dsSensors.begin();
  }
  dsSensors.setResolution(12);
  delay(2100); // allow a DHT22 reading after each boot
  r.dhtC = scaledValue(dhtSensor.readTemperature(), -40, 80);
  r.humidity = scaledValue(dhtSensor.readHumidity(), 0, 100);
  dsSensors.requestTemperatures();
  r.shortC = scaledValue(dsSensors.getTempC(SENSOR_SHORT), -55, 125);
  r.longC = scaledValue(dsSensors.getTempC(SENSOR_LONG), -55, 125);
  // 85 C is the DS18B20 power-on scratchpad value; flag for this apartment test.
  if (r.shortC == 8500) r.shortC = NA_TEMP;
  if (r.longC == 8500) r.longC = NA_TEMP;
  r.flags |= 2;
}

static String addrHex(const uint8_t *a) {
  String t = "{";
  for (int i = 0; i < 8; ++i) {
    char b[8];
    snprintf(b, sizeof b, "0x%02X%s", a[i], i < 7 ? "," : "}");
    t += b;
  }
  return t;
}
// Lists the 1-Wire temperature sensors actually found and whether the two configured IDs
// (SENSOR_SHORT = Ext 1, SENSOR_LONG = Ext 2 in config_hardware.h) are among them.
String oneWireReport() {
  dsSensors.begin();
  unsigned n = dsSensors.getDeviceCount();
  String r = "[1-Wire] gefundene Temperatursensoren auf GPIO" + String(ONEWIRE_PIN) + ": " + String(n) + "\n";
  bool foundShort = false, foundLong = false;
  for (unsigned i = 0; i < n; ++i) {
    DeviceAddress a;
    if (!dsSensors.getAddress(a, i)) continue;
    bool isShort = !memcmp(a, SENSOR_SHORT, 8), isLong = !memcmp(a, SENSOR_LONG, 8);
    foundShort |= isShort;
    foundLong |= isLong;
    r += "  " + addrHex(a) + (isShort ? "  = SENSOR_SHORT (Ext 1)" : isLong ? "  = SENSOR_LONG (Ext 2)" : "  (nicht konfiguriert)") + "\n";
  }
  r += String("  SENSOR_SHORT (Ext 1): ") + (foundShort ? "gefunden" : "NICHT gefunden") + "\n";
  r += String("  SENSOR_LONG (Ext 2): ") + (foundLong ? "gefunden" : "NICHT gefunden") + "\n";
  if (n && (!foundShort || !foundLong))
    r += "  Hinweis: gefundene Adresse in config_hardware.h bei SENSOR_SHORT/SENSOR_LONG eintragen.\n";
  if (!n) r += "  Hinweis: kein Sensor antwortet - Verkabelung, 3,3 V/GND und Pull-up (4,7 kOhm) pruefen.\n";
  return r;
}
void initSensors() {
  pinMode(MAINS_ADC_PIN, INPUT);
  analogReadResolution(12);
  analogSetPinAttenuation(MAINS_ADC_PIN, ADC_11db);
  initGauge();
}
Reading readSensors(Supply s) {
  Reading r{};
  r.source = (uint8_t)s;
  r.headerMv = readHeaderMv();
  r.dhtC = r.humidity = r.shortC = r.longC = NA_TEMP;
  sampleGauge(r);
  sampleTemperatures(r);
  return r;
}
