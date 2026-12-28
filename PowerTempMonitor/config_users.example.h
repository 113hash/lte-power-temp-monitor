#pragma once
#include <stdint.h>
// Fill these locally. Up to four users; blank entries are disabled.
// phone: international format, "+" then digits only (e.g. "+4915112345678"), unique per user.
// email: the address this user's reports go to.
// Only SMS from these numbers are answered; all commands are allowed for them (no signing).
// level: INFO = short, plain texts (default); DEBUG = technical texts, full mails and the technical
// messages (startup mail, sensor fault, mail failure, Wi-Fi/mobile 12 h, self-test). A missing level = INFO.
enum UserLevel : uint8_t { INFO = 0, DEBUG = 1 };
struct User {
  const char *phone;
  const char *email;
  UserLevel level;
};
constexpr User USERS[4] = {
    {"", "", INFO}, // 1: primary / reminders
    {"", "", INFO}, // 2
    {"", "", INFO}, // 3
    {"", "", INFO}  // 4
};
