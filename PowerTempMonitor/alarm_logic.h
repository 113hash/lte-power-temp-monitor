#pragma once
#include <stdint.h>
#include <limits.h>
// Portable predicates shared by ESP32 firmware and host tests.
namespace logic {
constexpr uint8_t level(int16_t air, int32_t t1, int32_t t2, int32_t t3) {
  return air == INT16_MIN ? 0 : air < t3 * 10 ? 3 : air < t2 * 10 ? 2 : air < t1 * 10 ? 1 : 0;
}
constexpr bool tempCall(int16_t air, int16_t water1, int16_t water5, int32_t t3, int32_t veto) {
  return air != INT16_MIN && air < t3 * 10 && (water1 == INT16_MIN || water1 <= veto * 10) &&
         (water5 == INT16_MIN || water5 <= veto * 10);
}
constexpr unsigned retryDelay(unsigned n) {
  return n == 0 ? 300 : n == 1 ? 900 : n == 2 ? 1800 : 3600;
}
constexpr unsigned contact(unsigned attempts) {
  return attempts / 2;
}
constexpr uint8_t failure(uint8_t n) {
  return n < 255 ? n + 1 : 255;
}
constexpr bool fallback(uint8_t n, bool already) {
  return n == 3 && !already;
}
constexpr uint8_t powerLevel(uint64_t age, int32_t smsMin, int32_t callMin) {
  return age >= uint64_t(callMin) * 60 ? 2 : age >= uint64_t(smsMin) * 60 ? 1 : 0;
}
} // namespace logic
