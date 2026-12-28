#pragma once
#include <Arduino.h>
#include "settings_default.h"
String settingsJson(const Settings &);
bool parseSettings(const String &, Settings &, bool *migrated = nullptr); // migrated: schema 1 file updated
bool validSettings(const Settings &);
bool changeSetting(Settings &, const String &, const String &);
String getSetting(const Settings &, const String &);
