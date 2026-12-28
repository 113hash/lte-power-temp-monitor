#include "mail.h"
#include "watchdog.h"
#include "texte.h"
#include "timekeeping.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_sntp.h>
#include <time.h>
#include <string.h>
#include <limits.h>
#define ENABLE_SMTP
#include <ReadyMail.h>
#include "config_secrets.h"
#include "mailbox_ca.h"
static volatile bool synced = false;
static String lastMailError = "";
String mailLastError() {
  return lastMailError;
}
static void syncCB(struct timeval *) {
  synced = true;
}
void wifiStop() {
  // Disconnect first and give the driver a moment, so switching off does not log
  // "wifi:timeout when WiFi un-init".
  if (WiFi.getMode() != WIFI_OFF) {
    WiFi.disconnect(true, false);
    delay(100);
    WiFi.mode(WIFI_OFF);
  }
}
static bool wifiConfigured(size_t i) {
  const char *s = WIFI_NETWORKS[i].ssid;
  return s && s[0] && strncmp(s, "SSID_", 5) != 0; // skip blank and untouched placeholder entries
}
static bool wifiTry(size_t i, uint32_t ms) {
  WiFi.disconnect(false, false);
  WiFi.begin(WIFI_NETWORKS[i].ssid, WIFI_NETWORKS[i].password);
  uint32_t begin = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - begin < ms) {
    delay(100);
    feedWatchdog();
  }
  bool okConn = WiFi.status() == WL_CONNECTED;
  if (okConn)
    Serial.printf("[WLAN] verbunden mit \"%s\" nach %lu ms, RSSI %d dBm, IP %s\n", WIFI_NETWORKS[i].ssid,
                  (unsigned long)(millis() - begin), (int)WiFi.RSSI(), WiFi.localIP().toString().c_str());
  else
    Serial.printf("[WLAN] \"%s\": keine Verbindung nach %lu ms (Status %d; 1=SSID nicht gefunden, "
                  "4=Verbindung fehlgeschlagen/Passwort?, 6=getrennt)\n",
                  WIFI_NETWORKS[i].ssid, (unsigned long)(millis() - begin), (int)WiFi.status());
  return okConn;
}
// Scans first and tries only configured networks that are in range, strongest first, each with the
// remaining time. Several configured networks therefore no longer split the connect time.
bool wifiConnect(unsigned limitMs) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("lte-power-temp-monitor");
  WiFi.setAutoReconnect(false);
  size_t configured = 0;
  for (size_t i = 0; i < WIFI_NETWORK_COUNT; ++i)
    if (wifiConfigured(i)) ++configured;
  if (!configured) {
    Serial.println("[WLAN] kein Netz in config_secrets.h eingetragen");
    return false;
  }
  uint32_t t = millis();
  int found = WiFi.scanNetworks(false, false);
  feedWatchdog();
  if (found < 0) { // scan failed: fall back to trying every configured network in order
    for (size_t i = 0; i < WIFI_NETWORK_COUNT && millis() - t < limitMs; ++i)
      if (wifiConfigured(i) && wifiTry(i, (limitMs - (millis() - t)) / configured)) return true;
    return false;
  }
  int32_t rssi[WIFI_NETWORK_COUNT];
  for (size_t i = 0; i < WIFI_NETWORK_COUNT; ++i) {
    rssi[i] = INT32_MIN;
    if (!wifiConfigured(i)) continue;
    for (int k = 0; k < found; ++k)
      if (WiFi.SSID(k) == WIFI_NETWORKS[i].ssid && WiFi.RSSI(k) > rssi[i]) rssi[i] = WiFi.RSSI(k);
  }
  WiFi.scanDelete();
  String seen;
  for (size_t i = 0; i < WIFI_NETWORK_COUNT; ++i)
    if (rssi[i] != INT32_MIN) seen += String(seen.length() ? ", " : "") + WIFI_NETWORKS[i].ssid + " (" + rssi[i] + " dBm)";
  Serial.println("[WLAN] Scan: " + String(found) + " Netze, davon konfiguriert in Reichweite: " +
                 (seen.length() ? seen : String("keines")));
  while (millis() - t < limitMs) {
    size_t best = WIFI_NETWORK_COUNT;
    for (size_t i = 0; i < WIFI_NETWORK_COUNT; ++i)
      if (rssi[i] != INT32_MIN && (best == WIFI_NETWORK_COUNT || rssi[i] > rssi[best])) best = i;
    if (best == WIFI_NETWORK_COUNT) return false; // no configured network in range
    rssi[best] = INT32_MIN;
    if (wifiTry(best, limitMs - (millis() - t))) return true;
  }
  return false;
}
bool syncTime() {
  synced = false;
  sntp_set_time_sync_notification_cb(syncCB);
  // the home router first (a FRITZ!Box and many others answer NTP locally, no internet hop),
  // then two large anycast services. SNTP is restarted so each call sends a fresh request.
  static char gw[16];
  snprintf(gw, sizeof gw, "%s", WiFi.gatewayIP().toString().c_str());
  if (esp_sntp_enabled()) esp_sntp_stop();
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "time.cloudflare.com", "de.pool.ntp.org", gw); // router last
  uint32_t t = millis();
  while (!synced && millis() - t < 15000) {
    delay(100);
    feedWatchdog();
  }
  if (synced && plausibleTime(time(nullptr))) {
    noteTimeSync("NTP");
    return true;
  }
  return false;
}
String localStamp(time_t t) {
  if (!t) t = time(nullptr);
  if (t < 1767225600) return TXT_ZEIT_UNBEKANNT;
  struct tm tm {};
  localtime_r(&t, &tm);
  char b[40];
  strftime(b, sizeof b, "%d.%m.%Y %H:%M:%S", &tm);
  return String(b) + (tm.tm_isdst > 0 ? " MESZ" : " MEZ");
}
static void smtpStatus(SMTPStatus status) {
  Serial.printf("[SMTP] state=%d code=%d error=%d\n", (int)status.state, (int)status.statusCode,
                (int)status.errorCode);
}
String wifiTest() {
  bool okConn = wifiConnect();
  String r = okConn ? "WLAN OK" : "WLAN NICHT verbunden";
  if (okConn) r += syncTime() ? ", NTP OK, Zeit " + localStamp() : ", NTP keine Antwort";
  wifiStop();
  return r;
}
MailResult sendMail(const char *address, const String &subject, const String &body) {
  feedWatchdog();
  lastMailError = "";
  if (!wifiConnect()) {
    wifiStop();
    lastMailError = "kein WLAN";
    return MailResult::NoWifi;
  }
  feedWatchdog();
  // NTP only when the clock is not valid (mobile network time is the primary source).
  if (!plausibleTime(time(nullptr))) Serial.println(syncTime() ? "[NTP] Zeit synchronisiert" : "[NTP] keine Antwort");
  feedWatchdog();
  if (time(nullptr) < 1767225600) { // no trustworthy clock: TLS cannot be validated
    wifiStop();
    lastMailError = "keine gueltige Uhrzeit (NTP nicht erreichbar)";
    return MailResult::Failed;
  }
  WiFiClientSecure tls;
  tls.setCACert(MAILBOX_ROOT_CA);
  tls.setHandshakeTimeout(15);
  SMTPClient smtp(tls);
  bool result = false;
  smtp.connect("smtp.mailbox.org", 465, smtpStatus);
  feedWatchdog();
  if (!smtp.isConnected()) lastMailError = "SMTP/TLS-Verbindung fehlgeschlagen";
  if (smtp.isConnected()) {
    smtp.authenticate(SMTP_EMAIL, SMTP_APP_PASSWORD, readymail_auth_password);
    if (!smtp.isAuthenticated()) lastMailError = "SMTP-Anmeldung fehlgeschlagen (Adresse/App-Passwort?)";
    if (smtp.isAuthenticated()) {
      SMTPMessage msg;
      msg.headers.add(rfc822_from, String("\"") + TXT_ABSENDER + "\" <" + SMTP_EMAIL + ">"); // name in texte.h
      msg.headers.add(rfc822_to, String(address));
      msg.headers.add(rfc822_subject, subject);
      String text = "Versandzeit: " + localStamp() + "\n\n" + body;
      if (TXT_MAIL_FUSSZEILE[0]) text += String("\n\n") + TXT_MAIL_FUSSZEILE + "\n";
      text.replace("\n", "\r\n");
      msg.text.body(text.c_str());
      msg.timestamp = time(nullptr);
      feedWatchdog();
      result = smtp.send(msg);
      if (!result) lastMailError = "SMTP-Versand abgelehnt";
    }
  }
  smtp.stop();
  tls.stop();
  wifiStop();
  feedWatchdog();
  return result ? MailResult::Sent : MailResult::Failed;
}
