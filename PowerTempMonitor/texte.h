#pragma once
// ============================================================================================
// texte.h - all texts in SMS, e-mails and SMS replies. Edit here, then compile and upload again.

// Rules:
// - Umlauts are allowed: ae/oe/ue/ss are substituted automatically (SMS must use the GSM
// alphabet). Avoid [ ] { } ~ ^ | \ and ` (they are removed from SMS).
// - An SMS has at most 160 characters. The firmware builds each SMS in up to four steps,
// from long to short (LANG -> KURZ -> MINI), and uses the first one that fits. Keep the
// short texts (_KURZ, _MINI) really short.
// - "\n" is a line break.
// ============================================================================================

// two text styles. INFO contacts (level in config_users.h) get the short, plain texts at the end of this
// file (TXT_I_...); DEBUG contacts get the compact technical SMS and the full mail.

// --- Device name (start of every SMS and e-mail subject) -------------------------------------
#define TXT_GERAET "Power Temp Monitor"
#define TXT_ABSENDER "Power Temp Monitor" // e-mail sender name (From:), before the address

// --- Sensor names ----------------------------------------------------------------------------
// Long names: e-mail, monthly report, fault messages
#define TXT_LUFT "Innen"         // board sensor DHT22 (with humidity), inside the house
#define TXT_FEUCHTE "Luftfeuchte"
#define TXT_EXT1 "Sensor 1"      // DS18B20 SENSOR_SHORT (config_hardware.h); location: ...
#define TXT_EXT2 "Sensor 2"      // DS18B20 SENSOR_LONG (config_hardware.h); location: ...
#define TXT_AKKUMESSUNG "Akku-Messung"
// SMS: line for both external sensors (LANG and KURZ form) and the MINI form
#define TXT_SMS_LUFT "Innen"
#define TXT_SMS_S1 "S1"
#define TXT_SMS_S2 "S2"
#define TXT_SMS_LUFT_MINI "I"

// --- Missing values --------------------------------------------------------------------------
#define TXT_NICHT_ERREICHBAR "nicht erreichbar" // sensor did not answer (e-mail, long SMS)
#define TXT_NICHT_ERREICHBAR_KURZ "n.e."        // same, short SMS forms
#define TXT_ZEIT_UNBEKANNT "Zeit unbekannt"     // clock not yet set

// --- Power supply ----------------------------------------------------------------------------
#define TXT_STROM_EIN "Netzstrom: EIN"
#define TXT_STROM_AUS "Strom aus - Akkubetrieb"
#define TXT_STROM_UNBEKANNT "Strom: unbekannt"
#define TXT_STROM_EIN_KURZ "Strom EIN"
#define TXT_STROM_AUS_KURZ "Akkubetrieb"
#define TXT_STROM_UNBEKANNT_KURZ "Strom ?"

// --- Battery -------------------------------------------------------------------------------
#define TXT_AKKU "Akku"                                  // followed by e.g. "78%"
#define TXT_AKKU_HINWEIS "geschaetzt aus Spannung"        // e-mail, after the voltage
#define TXT_AKKU_LAEDT "beim Laden ungenau"               // e-mail, while on mains

// --- SMS headline (after the device name) ----------------------------------------------------
// LANG KURZ
#define TXT_KEIN_KONTAKT              "KRITISCH: niemand telefonisch erreicht"
#define TXT_KEIN_KONTAKT_KURZ                                                  "KRIT: kein Kontakt"
#define TXT_KRITISCH                  "KRITISCH"
#define TXT_KRITISCH_KURZ                                                      "KRIT"
#define TXT_ALARM_STROM               "ALARM Stromausfall"
#define TXT_ALARM_STROM_KURZ                                                   "ALARM Strom"
#define TXT_ALARM_TEMP                "ALARM Temperatur"
#define TXT_ALARM_TEMP_KURZ                                                    "ALARM Temp"
#define TXT_ENTWARNUNG_STROM          "ENTWARNUNG Strom wieder da"
#define TXT_ENTWARNUNG_STROM_KURZ                                              "ENTWARNUNG Strom"
#define TXT_ENTWARNUNG_TEMP           "ENTWARNUNG Temperatur"
#define TXT_ENTWARNUNG_TEMP_KURZ                                               "ENTWARNUNG Temp"
#define TXT_ERINNERUNG_STROM          "WARNUNG Stromausfall dauert an"
#define TXT_ERINNERUNG_STROM_KURZ                                              "WARNUNG Strom"
#define TXT_AKKU_SCHWACH              "WARNUNG Akku schwach"
#define TXT_AKKU_SCHWACH_KURZ                                                  "Akku schwach"
#define TXT_AKKU_KRITISCH             "KRITISCH Akku fast leer"
#define TXT_AKKU_KRITISCH_KURZ                                                 "Akku fast leer"
#define TXT_WLAN_GESTOERT             "INFO WLAN gestoert seit"  
#define TXT_WLAN_GESTOERT_KURZ                                                 "INFO WLAN aus seit"
#define TXT_WLAN_WIEDER               "INFO WLAN wieder OK"
#define TXT_WLAN_WIEDER_KURZ                                                   "INFO WLAN OK"
#define TXT_KONTROLL_SMS              "Kontroll-SMS"
#define TXT_KONTROLL_SMS_KURZ                                                  "Kontrolle"
#define TXT_TEST_STROM                "TEST Stromausfall - Probealarm, Anrufe folgen"
#define TXT_TEST_STROM_KURZ                                                    "TEST Strom"
#define TXT_TEST_TEMP                 "TEST Temperatur - Probealarm, Anrufe folgen"
#define TXT_TEST_TEMP_KURZ                                                     "TEST Temp"
// Reply to STATUS (no alarm message):
#define TXT_STATUS_ALARM "ALARM"
#define TXT_STATUS_WARNUNG "WARNUNG"
#define TXT_STATUS_OK "OK"

// --- Additional SMS lines --------------------------------------------------------------------
#define TXT_MOBILFUNK_WIEDER "Mobilfunk wieder da"
#define TXT_MOBILFUNK_WIEDER_KURZ "Funk wieder da"
#define TXT_MAIL_FEHLER "E-Mail 3x fehlgeschlagen"
#define TXT_MAIL_FEHLER_KURZ "Mail 3x Fehler"
#define TXT_WLAN_AUS "WLAN AUS"
#define TXT_WLAN_OK "WLAN OK"
#define TXT_WLAN_UNBEKANNT "WLAN ?"
#define TXT_AUSFALL "Ausfall"        // followed by the minutes
#define TXT_MINUTEN "Min."

// --- E-mail subjects (after "<device name> - ") ----------------------------------------------
#define TXT_BETREFF_STATUS "Statusbericht"
#define TXT_BETREFF_MONAT "Monatsbericht"
#define TXT_BETREFF_START "System gestartet"
#define TXT_BETREFF_STROM_OK "ENTWARNUNG: Stromversorgung wiederhergestellt"
#define TXT_BETREFF_TEMP "WARNUNG Temperatur"
#define TXT_BETREFF_TEMP_OK "ENTWARNUNG Temperatur"
#define TXT_BETREFF_KONFIG "Konfiguration"
#define TXT_BETREFF_AKKU "WARNUNG Akku schwach"
#define TXT_BETREFF_STROMAUSFALL "ALARM Stromausfall"
#define TXT_BETREFF_ALARM_MAIL "ALARM (SMS nicht moeglich, Mobilfunk gestoert)"
#define TXT_BETREFF_MOBIL_AUS "INFO Mobilfunk gestoert"
#define TXT_BETREFF_MOBIL_OK "INFO Mobilfunk wieder OK"
#define TXT_BETREFF_SELBSTTEST "WARNUNG Modem-Selbsttest fehlgeschlagen"

// --- E-mail texts ----------------------------------------------------------------------------
// Footer under every e-mail (branding). Empty "" = no footer.
#define TXT_MAIL_FUSSZEILE "--\nLTE Power Temp Monitor | Open-Source-Firmware von 113hash\nhttps://113hash.com | https://github.com/113hash/lte-power-temp-monitor"
#define TXT_MAIL_TITEL "Power Temp Monitor"
#define TXT_MAIL_AUSFALLDAUER "Beobachtete Ausfalldauer:"
#define TXT_MAIL_SYSTEMWARNUNG "Systemwarnung: Sensor- oder Speicherstatus geaendert."
#define TXT_MAIL_GESTOERT "Gestoerte Sensoren:"
#define TXT_MAIL_KEINE "keine"
#define TXT_MAIL_SENSORFEHLER "Sensorfehler:"
#define TXT_MAIL_STROMAUSFALL_SEIT "Stromausfall seit mindestens"
#define TXT_MAIL_DAUER_UNBEKANNT "Urspruengliche Ausfalldauer unbekannt."
#define TXT_MAIL_WIEDERHERSTELLUNG "Wiederherstellungsbetrieb mit Voreinstellungen."
#define TXT_MAIL_EINST_GESPEICHERT "Gespeicherte Einstellungen:"
#define TXT_MAIL_EINST_AKTIV "Aktive Einstellungen:"
#define TXT_MAIL_EINST_HINWEIS "Aenderungen gelten nach REBOOT."
#define TXT_MAIL_STROMAUSFALL "Stromausfall erkannt. SMS-Alarm wird zusaetzlich gesendet."
#define TXT_MAIL_ALARMSTUFE "Temperatur-Alarmstufe (1-3):"
#define TXT_MAIL_ALARM_SMS "Diese Meldung konnte nicht per SMS gesendet werden (Mobilfunk gestoert). SMS-Text:"
#define TXT_MAIL_MOBIL_AUS "SMS und Anrufe sind nicht moeglich. Mobilfunk/Modem nicht erreichbar seit (Stunden):"
#define TXT_MAIL_MOBIL_OK "Mobilfunk wieder erreichbar."
#define TXT_MAIL_SELBSTTEST "Modem-Selbsttest nach dem woechentlichen Neustart fehlgeschlagen:"

// --- SMS replies to commands -----------------------------------------------------------------
#define TXT_ANTWORT_UNBEKANNT_EINST "Unbekannte Einstellung"
#define TXT_ANTWORT_KONFIG_OK "Konfiguration gueltig."
#define TXT_ANTWORT_KONFIG_FEHLT "Konfiguration fehlt/ungueltig."
#define TXT_ANTWORT_SET_FEHLER "Validierung FEHLER. Einstellungen unveraendert."
#define TXT_ANTWORT_SD_FEHLER "SD Schreibfehler. Aenderung nicht bestaetigt."
#define TXT_ANTWORT_SET_OK "Validierung OK. Gespeichert. REBOOT erforderlich. Einstellungs-E-Mail folgt."
#define TXT_ANTWORT_RESET_FEHLER "RESET nicht speicherbar (SD+NVS). Voreinstellungen aktiv bis Neustart."
#define TXT_ANTWORT_RESET "Voreinstellungen werden geladen. Neustart."
#define TXT_ANTWORT_REBOOT "Neustart mit gespeicherten Einstellungen."
#define TXT_ANTWORT_NETZ "Mobilfunk OK:"
#define TXT_ANTWORT_MODEM "Modem-Neustart."
#define TXT_ANTWORT_UNBEKANNT "Unbekannter Befehl" // followed by the text received
#define TXT_ANTWORT_BEISPIELE "Z.B. STATUS, STOP, TEST STROM, NETZ. Alle Befehle: HELP"
#define TXT_ANTWORT_STOP "Anrufe gestoppt. Alarm-SMS laufen weiter."
#define TXT_ANTWORT_STOP_NICHTS "Keine Anrufe aktiv."
#define TXT_ANTWORT_STOP_SCHON "Anrufrunde war schon beendet. Für diesen Alarm wird nicht mehr angerufen."
#define TXT_ANTWORT_USER_OK "Kontakt gespeichert:"
#define TXT_ANTWORT_USER_RESET "Kontakte wieder aus config_users.h."
#define TXT_ANTWORT_USER_FORMAT "Format: USER 2 +4917612345678 name@mail.de INFO (oder DEBUG) | USER 2 DEL | USER LIST | USER RESET"
#define TXT_ANTWORT_USER_DOPPELT "Nummer ist schon bei einem anderen Kontakt eingetragen."
#define TXT_ANTWORT_USER_LETZTER "Abgelehnt: mindestens ein DEBUG-Kontakt muss bleiben."
#define TXT_ANTWORT_USER_NUR_DEBUG "Kontakte aendern duerfen nur DEBUG-Kontakte."
#define TXT_ANTWORT_GUTHABEN_FEHLER "Guthabenabfrage ohne Antwort."
#define TXT_ANTWORT_TEST_NEIN "Test nicht moeglich: Alarm oder Anrufrunde laeuft."

// =============================================================================================
// INFO texts - short and plain (e.g. for older relatives). Temperatures as "Grad"
// (SMS have no degree sign). Example:
// Power Temp Monitor: STROMAUSFALL seit 19:40 Uhr
// Innen 12,5 Grad
// Sensor 1 3,1 Grad, Sensor 2 4,0 Grad
// Akku 85 %
// =============================================================================================
#define TXT_I_GRAD "Grad"
#define TXT_I_UHR "Uhr"
#define TXT_I_SEIT "seit"
#define TXT_I_GESTOERT "Fuehler gestoert"
#define TXT_I_TIEFSTE "Tiefste Temperatur"
#define TXT_I_STROM "STROMAUSFALL"
#define TXT_I_STROM_DAUER "Stromausfall dauert an"
#define TXT_I_STROM_WIEDER "Strom ist wieder da"
#define TXT_I_DAUERTE "Der Ausfall dauerte"
#define TXT_I_KUEHL "Es wird kuehl"
#define TXT_I_KALT "ACHTUNG KALT"
#define TXT_I_SEHR_KALT "ALARM SEHR KALT - Frostgefahr"
#define TXT_I_TEMP_OK "Temperatur wieder in Ordnung"
#define TXT_I_AKKU_SCHWACH "Akku des Monitors schwach"
#define TXT_I_AKKU_LEER "Akku des Monitors fast leer"
#define TXT_I_KEIN_KONTAKT "Niemand hat die Alarm-Anrufe angenommen"
#define TXT_I_ALLES_OK "Alles in Ordnung"
#define TXT_I_MINUTEN "Minuten"
#define TXT_I_STUNDEN "Stunden"
