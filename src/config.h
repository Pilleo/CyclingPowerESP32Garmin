#ifndef CONFIG_H
#define CONFIG_H

#include "ResistanceLevel.h"
#include <cstdint>

// --- PINOUT CONFIGURATION ---
// Sensor inputs rely on external pull-up/pull-down hardware (no internal pinMode
// is configured on input pins; GPIO 15 is also an ESP32 strapping pin).
constexpr uint8_t PIN_CADENCE = 15;
constexpr uint8_t PIN_LED = 27;
constexpr uint8_t PIN_WAKEUP = PIN_CADENCE;

constexpr ResistanceLevelPins RESISTANCE_PINS = {
    .backwards = 4, .limit = 18, .position = 23, .forwards = 19};

// --- COMMUNICATION ---
constexpr uint32_t SERIAL_BAUD_RATE = 115200;

// --- BLE ---
constexpr char BLE_DEVICE_NAME[] = "CX6";
// Telemetry notification interval in milliseconds.
constexpr int TIME_PERIOD_FOR_SENDING_DATA = 510;
// Fixed virtual drivetrain gear ratio (wheel revolutions per crank revolution).
constexpr uint8_t WHEEL_REVOLUTIONS_PER_CRANK_REVOLUTION = 3;

#endif // CONFIG_H
