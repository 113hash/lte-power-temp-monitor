#pragma once
#include <stddef.h>

struct WiFiNetwork {
  const char *ssid;
  const char *password;
};

// Any number of networks (add lines as needed). The firmware scans and connects to the strongest
// configured network in range; blank or untouched "SSID_..." entries are skipped.
constexpr WiFiNetwork WIFI_NETWORKS[] = {
    {"SSID_1", "WIFI_PASSWORD_1"},
    {"SSID_2", "WIFI_PASSWORD_2"},
    {"SSID_3", "WIFI_PASSWORD_3"},
    {"SSID_4", "WIFI_PASSWORD_4"},
    {"SSID_5", "WIFI_PASSWORD_5"}
};
constexpr size_t WIFI_NETWORK_COUNT = sizeof(WIFI_NETWORKS) / sizeof(WIFI_NETWORKS[0]);

constexpr char SMTP_EMAIL[] = "YOUR_ADDRESS@mailbox.org";
constexpr char SMTP_APP_PASSWORD[] = "YOUR_MAILBOX_APP_PASSWORD";
