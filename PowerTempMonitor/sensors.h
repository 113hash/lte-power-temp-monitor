#pragma once
#include <Arduino.h>
constexpr int16_t NA_TEMP = INT16_MIN;
enum class Supply : uint8_t { Unknown, External, Battery };
struct Reading {
  uint32_t elapsed;
  uint16_t headerMv;
  uint16_t gaugeMv;
  uint16_t socRaw;
  int16_t rateRaw;
  int16_t dhtC, humidity, shortC, longC;
  uint8_t source;
  uint8_t flags; // bit0=voltage valid, bit1=temp sampled, bit2=SOC valid, bit3=rate valid
  uint16_t versionRaw, voltageRaw;
  uint8_t versionErr, voltageErr, socErr, rateErr, attempts;
  uint8_t wakeCause, resetReason;
  uint8_t ackErrors[3];        // ACK probe for each attempt, 255 = not attempted
  uint8_t attemptErrors[3][4]; // version, voltage, SOC, rate; 255 = not attempted
};

void initSensors();
uint16_t readHeaderMv();
uint16_t readHeaderMvQuick();
Supply classifySupply(uint16_t headerMv, uint16_t vbatMv); // vbatMv 0 = unknown
Reading readSensors(Supply);
String oneWireReport();
