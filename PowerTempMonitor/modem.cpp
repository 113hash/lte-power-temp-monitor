#include "modem.h"
#include "watchdog.h"
#include "timekeeping.h"
#include "config_hardware.h"
#include <driver/rtc_io.h>
#include <driver/gpio.h>
HardwareSerial modem(1);
static bool powered = false, ready = false, uartOn = false;
static String receive(unsigned ms, const char *terminal = nullptr) {
  String s;
  s.reserve(768);
  uint32_t t = millis();
  while (millis() - t < ms) {
    while (modem.available()) {
      char c = modem.read();
      if (s.length() < 4096) s += c;
      if (terminal && s.endsWith(terminal)) return s;
      if (s.endsWith("\r\nOK\r\n") || s.endsWith("\r\nERROR\r\n") || s.indexOf("+CMS ERROR:") >= 0 ||
          s.indexOf("+CME ERROR:") >= 0)
        return s;
    }
    delay(5);
    feedWatchdog();
  }
  return s;
}
static String at(const String &c, unsigned ms = 1500, const char *terminal = nullptr) {
  if (!uartOn) return ""; // UART released (modem parked)
  while (modem.available())
    modem.read();
  modem.print(c);
  modem.print("\r");
  return receive(ms, terminal);
}
static bool ok(const String &s) {
  return s.indexOf("\r\nOK\r\n") >= 0;
}
// board schematic: GPIO21 is the modem SUPPLY switch (GPIO21 or DIP "4G" -> FDC6333C,
// VBAT -> VVBAT), not PWRKEY. PWRKEY is pressed automatically while the modem has power, so it boots by
// itself (15-20 s) and restarts after AT+CPOF while powered. With the DIP switch "4G" OFF the firmware
// switches the modem fully off between uses; with it ON the modem is always powered.
// supplyOn is kept across deep sleep (RTC memory) together with the held pin level.
RTC_DATA_ATTR static bool supplyOn = false;
static void setSupply(bool on) {
  digitalWrite(MODEM_POWER_PIN, on ? HIGH : LOW);
  supplyOn = on;
}
void modemInit() {
  gpio_deep_sleep_hold_dis();
  rtc_gpio_hold_dis((gpio_num_t)MODEM_POWER_PIN);
  rtc_gpio_deinit((gpio_num_t)MODEM_POWER_PIN);
  pinMode(MODEM_POWER_PIN, OUTPUT);
  digitalWrite(MODEM_POWER_PIN, supplyOn ? HIGH : LOW);
  rtc_gpio_hold_dis((gpio_num_t)MODEM_TX);
  rtc_gpio_deinit((gpio_num_t)MODEM_TX);
  modem.begin(115200, SERIAL_8N1, MODEM_RX, MODEM_TX);
  uartOn = true;
  powered = false;
  ready = false;
}
// True if the modem does not answer AT within about 2 s (two probes).
static bool modemSilent() {
  for (int i = 0; i < 2; ++i)
    if (ok(at("AT", 1000))) return false;
  return true;
}
// Hold the supply pin at its current level through deep sleep and release the UART pins.
static void parkPins() {
  modem.end();
  uartOn = false;
  pinMode(MODEM_RX, INPUT);
  pinMode(MODEM_TX, INPUT);
  powered = ready = false;
  rtc_gpio_init((gpio_num_t)MODEM_POWER_PIN);
  rtc_gpio_set_direction((gpio_num_t)MODEM_POWER_PIN, RTC_GPIO_MODE_OUTPUT_ONLY);
  rtc_gpio_set_level((gpio_num_t)MODEM_POWER_PIN, supplyOn ? 1 : 0);
  rtc_gpio_hold_en((gpio_num_t)MODEM_POWER_PIN);
}
void modemOff() {
  RTC_DATA_ATTR static bool hinted = false; // once per power-on: tell if the DIP switch keeps it powered
  bool wasOn = supplyOn || powered;
  if (wasOn) {
    if (powered) hangup();
    if (ok(at("AT", 800))) {
      at("AT+CPOF", 3000, "POWER DOWN"); // orderly network detach before the supply is cut
      delay(2000);
    }
  }
  setSupply(false);
  if (wasOn && !hinted) {
    delay(1500);
    if (!modemSilent())
      Serial.println("[MODEM] HINWEIS: Modem hat weiter Strom - 4G-Schalter auf OFF stellen (sonst kein Stromsparen)");
    else
      Serial.println("[MODEM] aus (Versorgung GPIO21 getrennt)");
    hinted = true;
  }
  parkPins();
}
// Keep the modem powered through deep sleep (mains, or while a call sequence needs it).
void modemKeep() {
  parkPins();
}
static bool reg(const String &s) {
  int p = s.indexOf(':');
  if (p < 0) return false;
  int c = s.indexOf(',', p);
  if (c < 0) return false;
  int n = s.substring(c + 1).toInt();
  return n == 1 || n == 5;
}
bool modemRegistered() {
  return ready && (reg(at("AT+CEREG?")) || reg(at("AT+CREG?")));
}
static String lastError = "";
static bool answeredLast = true;
static String oneLine(String r) {
  r.replace("\r", " ");
  r.replace("\n", " ");
  r.trim();
  while (r.indexOf("  ") >= 0)
    r.replace("  ", " ");
  return r.length() ? r : String("(keine Antwort)");
}
static bool waitForAT(uint32_t ms) {
  uint32_t t = millis();
  while (millis() - t < ms) {
    if (ok(at("AT", 1000))) return true;
    feedWatchdog();
  }
  return false;
}
// The A7670E boots by itself 15-20 s after its supply is switched on ("*ATREADY: 1").
static void powerOn() {
  if (powered) return;
  modemInit();
  powered = true;
  uint32_t t0 = millis();
  if (supplyOn) {
    if (waitForAT(25000)) return;
    Serial.println("[MODEM] antwortet nicht, Versorgung aus/ein");
    setSupply(false);
    delay(2000);
    t0 = millis();
  }
  setSupply(true);
  Serial.println("[MODEM] Versorgung EIN (GPIO21), warte auf Start (max 35 s)");
  if (waitForAT(35000))
    Serial.println("[MODEM] Modem bereit nach " + String((millis() - t0) / 1000) + " s");
  else
    Serial.println("[MODEM] keine Antwort nach dem Einschalten");
}
bool modemRegister(unsigned seconds) {
  powerOn();
  Serial.println("[MODEM] Registrierung laeuft (max " + String(seconds) + " s, serielle Befehle warten)");
  bool answered = false;
  String cpin, creg;
  uint32_t t = millis();
  while (millis() - t < seconds * 1000UL) {
    if (!ready && ok(at("AT", 1000))) {
      answered = true;
      at("ATE0");
      ready = ok(at("AT+CMGF=1")) && ok(at("AT+CSCS=\"GSM\""));
      if (ready) {
        at("ATH");
        at("AT+CSMP=17,167,0,0");
        at("AT+CNMI=2,1,0,0,0");
        at("AT+CPMS=\"SM\",\"SM\",\"SM\"");
        at("AT+CTZU=1"); // let the network (NITZ) set the modem clock and time zone
      }
    }
    if (ready) {
      answered = true;
      if (modemRegistered()) {
        lastError = "";
        answeredLast = true;
        Serial.println("[MODEM] registriert nach " + String((millis() - t) / 1000) + " s");
        return true;
      }
      cpin = oneLine(at("AT+CPIN?"));
      creg = oneLine(at("AT+CEREG?")) + " / " + oneLine(at("AT+CREG?"));
    }
    delay(1000);
    feedWatchdog();
  }
  answeredLast = answered;
  // Say why, so a bench failure can be told apart: power/UART vs SIM vs network.
  if (!answered)
    lastError = "Modem antwortet nicht auf AT (Strom GPIO" + String(MODEM_POWER_PIN) + " / 4G-Schalter, UART RX" +
                String(MODEM_RX) + "/TX" + String(MODEM_TX) + ")";
  else if (!ready)
    lastError = "Modem antwortet, SMS-Textmodus nicht einstellbar";
  else if (cpin.indexOf("READY") < 0)
    lastError = "SIM nicht bereit: " + cpin + " (PIN deaktiviert? SIM eingelegt?)";
  else
    lastError = "SIM OK, nicht im Netz registriert: " + creg + " (Antenne? Netzabdeckung?)";
  Serial.println("[MODEM] Registrierung fehlgeschlagen: " + lastError);
  return false;
}
bool modemResponsive() {
  return answeredLast;
}
String modemLastError() {
  return lastError;
}
String modemDiagnose() {
  powerOn();
  String r = "AT: " + oneLine(at("AT", 1000));
  r += "\nATI: " + oneLine(at("ATI", 1500));
  r += "\nSIM (AT+CPIN?): " + oneLine(at("AT+CPIN?"));
  r += "\nSignal (AT+CSQ): " + oneLine(at("AT+CSQ"));
  r += "\nLTE (AT+CEREG?): " + oneLine(at("AT+CEREG?"));
  r += "\nGSM (AT+CREG?): " + oneLine(at("AT+CREG?"));
  r += "\nBetreiber (AT+COPS?): " + oneLine(at("AT+COPS?", 5000));
  if (lastError.length()) r += "\nLetzter Fehler: " + lastError;
  return r;
}
String modemRaw(const String &command) {
  powerOn();
  return oneLine(at(command, 5000));
}
bool sendSMS(const char *phone, const String &body) {
  if (!ready || body.length() > 160 || !body.length()) return false;
  for (unsigned i = 0; i < body.length(); ++i) {
    unsigned char c = body[i];
    if (c >= 128 || c == 26 || c == '`' || c == '{' || c == '}' || c == '[' || c == ']' || c == '\\' ||
        c == '^' || c == '~' || c == '|')
      return false;
  }
  String r = at(String("AT+CMGS=\"") + phone + "\"", 5000, ">");
  if (r.indexOf('>') < 0) return false;
  modem.print(body);
  modem.write(26);
  r = receive(35000);
  return r.indexOf("+CMGS:") >= 0 && ok(r);
}
bool readSMS(Inbound &m) {
  String r = at("AT+CMGL=\"ALL\"", 5000);
  int p = r.indexOf("+CMGL:");
  if (p < 0) return false;
  int end = r.indexOf('\n', p);
  if (end < 0) return false;
  String h = r.substring(p, end);
  m.index = h.substring(6).toInt();
  int q = h.indexOf('"'), q2 = h.indexOf('"', q + 1), q3 = h.indexOf('"', q2 + 1),
      q4 = h.indexOf('"', q3 + 1);
  if (q3 < 0 || q4 < 0) return false;
  m.sender = h.substring(q3 + 1, q4);
  int stop = r.indexOf("\r\n", end + 1);
  if (stop < 0) return false;
  m.body = r.substring(end + 1, stop);
  m.body.trim();
  return m.index >= 0;
}
bool deleteSMS(int n) {
  return ok(at(String("AT+CMGD=") + n));
}
static String dialErr;
// make sure no call or playback is still active, then dial; one retry after 3 s.
bool dial(const char *p) {
  dialErr = "";
  if (!ready) {
    dialErr = "Modem nicht bereit";
    return false;
  }
  at("AT+CCMXSTOP", 1000);
  if (at("AT+CLCC", 2000).indexOf("+CLCC:") >= 0) {
    at("ATH", 2000);
    delay(2000);
  }
  for (int k = 0; k < 2; ++k) {
    String r = at(String("ATD") + p + ";", 8000);
    if (ok(r)) return true;
    dialErr = oneLine(r);
    delay(3000);
    feedWatchdog();
  }
  return false;
}
// USSD request (e.g. prepaid balance). Returns the network's text (may be UCS2 hex), "" on failure.
String modemUssd(const char *code) {
  if (!ready) return "";
  String r = at(String("AT+CUSD=1,\"") + code + "\",15", 2000);
  uint32_t t = millis();
  while (r.indexOf("+CUSD:") < 0 && millis() - t < 20000) {
    r += receive(1000, "\r\n");
    feedWatchdog();
  }
  delay(300);
  r += receive(500);
  // always close the USSD session (also without an answer) and drain a late +CUSD, so it
  // cannot end up in the reply of the next AT command (registration check, SMS).
  at("AT+CUSD=2", 1500);
  receive(1500);
  Serial.println("[MODEM] USSD " + String(code) + ": " + oneLine(r));
  int p = r.indexOf("+CUSD:");
  if (p < 0) return "";
  int a = r.indexOf('"', p), b = a >= 0 ? r.indexOf('"', a + 1) : -1;
  return (a >= 0 && b > a) ? r.substring(a + 1, b) : String("");
}
String modemDialError() {
  return dialErr;
}
int callStatus() {
  String r = at("AT+CLCC", 2000);
  int p = r.indexOf("+CLCC:");
  if (p < 0) return ok(r) ? 2 : 1;
  int a = r.indexOf(',', p), b = r.indexOf(',', a + 1);
  if (a < 0 || b < 0) return 1;
  int state = r.substring(b + 1).toInt();
  int dir = r.substring(a + 1).toInt();
  if (dir != 0) return 1;
  return state == 0 ? 0 : ((state == 2 || state == 3) ? 1 : 2);
}
// incoming calls are never answered; they are rejected so the modem is free for SMS and alarm
// calls. Returns the caller's number ("" = no incoming call).
String modemRejectIncoming() {
  if (!ready) return "";
  String r = at("AT+CLCC", 2000);
  int p = r.indexOf("+CLCC:");
  while (p >= 0) {
    int a = r.indexOf(',', p), b = a >= 0 ? r.indexOf(',', a + 1) : -1;
    if (a > 0 && b > a && r.substring(a + 1, b).toInt() == 1) {
      int q1 = r.indexOf('"', p), q2 = q1 >= 0 ? r.indexOf('"', q1 + 1) : -1;
      String num = (q1 >= 0 && q2 > q1) ? r.substring(q1 + 1, q2) : String("?");
      at("AT+CHUP", 3000);
      return num.length() ? num : String("?");
    }
    p = r.indexOf("+CLCC:", p + 6);
  }
  return "";
}
void hangup() {
  if (powered) at("ATH", 2000);
}
// call announcements. The files live in the modem's own flash (C:/), so they are copied only once
// (size check with AT+FSATTRI) and stay there across power cycles.
static bool fileSize(const char *path, long &size) {
  String r = at(String("AT+FSATTRI=\"") + path + "\"", 2000);
  int p = r.indexOf("+FSATTRI:");
  if (p < 0) return false;
  size = r.substring(p + 9).toInt();
  return true;
}
// the modem refuses CFTRANRX onto an existing file (new recordings): delete an old copy first.
void modemDropIfChanged(const char *path, size_t len) {
  if (!ready) return;
  long size = -1;
  if (fileSize(path, size) && size != (long)len) {
    String r = at(String("AT+FSDEL=\"") + path + "\"", 3000);
    Serial.println(String("[MODEM] alte Ansage ") + path + " geloescht: " + oneLine(r));
  }
}
bool modemStoreFile(const char *path, const uint8_t *data, size_t len) {
  if (!ready) return false;
  long size = -1;
  if (fileSize(path, size) && size == (long)len) return true;
  modemDropIfChanged(path, len);
  Serial.println(String("[MODEM] Ansage ") + path + " wird kopiert (" + String(len) + " Bytes, ca. " +
                 String(len / 10000 + 1) + " s)");
  String r = at(String("AT+CFTRANRX=\"") + path + "\"," + String(len), 5000, ">");
  if (r.indexOf('>') < 0) {
    Serial.println("[MODEM] Kopieren abgelehnt: " + oneLine(r) + " | Speicher: " + oneLine(at("AT+FSMEM", 2000)));
    return false;
  }
  for (size_t o = 0; o < len; o += 1024) {
    size_t n = len - o < 1024 ? len - o : 1024;
    modem.write(data + o, n);
    modem.flush();
    feedWatchdog();
  }
  r = receive(15000);
  bool good = ok(r) && fileSize(path, size) && size == (long)len;
  Serial.println(String("[MODEM] Ansage ") + path + (good ? " gespeichert" : " FEHLER: " + oneLine(r)));
  return good;
}
bool modemPlayRemote(const char *path) {
  if (!ready) return false;
  String r = at(String("AT+CCMXPLAY=\"") + path + "\",1,0", 3000);
  if (!ok(r)) Serial.println("[MODEM] Ansage nicht abspielbar: " + oneLine(r));
  return ok(r);
}
void modemStopPlay() {
  if (powered) at("AT+CCMXSTOP", 1500);
}
// Network time from the modem clock (AT+CCLK?, set by the network via NITZ). Reply format:
// +CCLK: "yy/MM/dd,hh:mm:ss+zz" with local time and zz = offset in quarter hours. Returns UTC.
bool modemNetworkTime(time_t &utc) {
  if (!ready) return false;
  String r = at("AT+CCLK?", 1500);
  int p = r.indexOf("+CCLK: \"");
  if (p < 0 || r.length() < (unsigned)p + 28) return false;
  String v = r.substring(p + 8, p + 28); // yy/MM/dd,hh:mm:ss+zz
  if (v[2] != '/' || v[5] != '/' || v[8] != ',' || v[11] != ':' || v[14] != ':') return false;
  int yy = v.substring(0, 2).toInt(), mo = v.substring(3, 5).toInt(), dd = v.substring(6, 8).toInt();
  int hh = v.substring(9, 11).toInt(), mi = v.substring(12, 14).toInt(), ss = v.substring(15, 17).toInt();
  int q = v.substring(18, 20).toInt();
  if (v[17] == '-') q = -q;
  else if (v[17] != '+') return false;
  if (mo < 1 || mo > 12 || dd < 1 || dd > 31 || hh > 23 || mi > 59 || ss > 60 || q < -56 || q > 56) return false;
  utc = utcFromCivil(2000 + yy, mo, dd, hh, mi, ss) - (time_t)q * 15 * 60;
  return plausibleTime(utc); // an unset modem clock (e.g. 1970/2000) is rejected here
}
String modemSignal() {
  return at("AT+CSQ", 1000);
}
