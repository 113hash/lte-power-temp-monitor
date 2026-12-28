#pragma once
#include <Arduino.h>
// power detection from the 5V header AND its difference to the battery voltage.
// Bench values (12/2026): on battery the header reads vbat-450 mV (hub OFF) up to vbat+280 mV (hub ON),
// at most about 4.46 V. External supply: 1 A USB charger 4.53-4.74 V, PC USB 4.66-4.87 V, always
// 355-600 mV above vbat. External = header >= EXT_MIN_MV and header - vbat >= EXT_DIFF_MV.
// Battery = header < EXT_MIN_MV or header - vbat <= BAT_DIFF_MV. In between: keep the current state.
constexpr uint16_t EXT_MIN_MV = 4400;
constexpr int16_t EXT_DIFF_MV = 320;
constexpr int16_t BAT_DIFF_MV = 300;
// Without a valid battery voltage (gauge error) only the header is used:
constexpr uint16_t MAINS_PRESENT_MV = 4500;
constexpr uint16_t MAINS_ABSENT_MV = 4300;
constexpr uint16_t BATTERY_STOP_MV = 3450; // was 3550 (now ~26 % by the new curve) // warning only, not cell cutoff
constexpr uint16_t VBAT_HIGH_MV = 4350;    // rail warning, not a cell charging limit
constexpr int MAINS_ADC_PIN = 2;
constexpr int DHT_PIN = 3;
constexpr int ONEWIRE_PIN = 7;
constexpr int GAUGE_SDA = 15;
constexpr int GAUGE_SCL = 16;
// DS18B20 addresses of YOUR probes: the serial command SENSOREN lists them. Sensor 1 = SENSOR_SHORT, Sensor 2 = SENSOR_LONG.
constexpr uint8_t SENSOR_SHORT[8] = {0x28, 0x8B, 0x59, 0x59, 0x75, 0x25, 0x0B, 0xE5};
constexpr uint8_t SENSOR_LONG[8] = {0x28, 0x7B, 0x74, 0xFC, 0x74, 0x25, 0x0B, 0x00};

// Waveshare V2 onboard SDMMC, 1-bit mode.
constexpr int SD_CLK = 5, SD_CMD = 4, SD_DATA = 6;

constexpr int MODEM_RX = 17, MODEM_TX = 18;
// modem SUPPLY switch on board (schematic: GPIO21 -> FDC6333C VBAT->VVBAT). DIP "4G" must
// be OFF, otherwise the modem is always powered. (GPIO33 from the Waveshare FAQ is a different board
// variant; on the ESP32-S3R8 it belongs to the PSRAM.)
constexpr int MODEM_POWER_PIN = 21;
// USSD code for the prepaid balance, shown in the DEBUG status mail (weekly query on mains) and by the
// SMS command GUTHABEN. Vodafone CallYa: "*106#". Empty "" = off.
constexpr char BALANCE_USSD[] = "*106#"; // *106# answers without a menu (*100# opens one)

// Battery: Sony US18650VTC6 (3000 mAh). The MAX17048 gauge's own SOC is not calibrated for this cell
// (it reads above 100 %), so the charge level is estimated from the cell voltage under the light load of
// this device. Points: {millivolts, percent}, descending. Readings while charging (mains) read high.
// 4030-3740 mV fitted to the overnight bench discharge of 18./19.12.2026 (16 h, constant load),
// anchored at 4000 mV = 82 % and 3740 mV = 42 %; the rest is the typical VTC6 open-circuit curve.
// lower part (3.88-3.25 V) measured on 21./22.12.2026: constant ~90 mA from 3.88 V to 3.25 V in
// 21.2 h, % linear in time; upper part as before (3.88 V = 66 %). 3.25 V = about 2 % (switched off there).
constexpr uint16_t BATT_CURVE[][2] = {{4180, 100}, {4100, 96}, {4030, 90}, {4000, 82}, {3960, 76}, {3920, 71},
                                      {3880, 66},  {3850, 62}, {3800, 59}, {3760, 52}, {3720, 46}, {3680, 40},
                                      {3640, 36},  {3600, 31}, {3560, 27}, {3500, 21}, {3450, 15}, {3400, 10},
                                      {3350, 7},   {3300, 4},  {3250, 2},  {3000, 0}};
