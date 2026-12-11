#include <Arduino.h>

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Kies NodeMCU-32S als bord in Arduino IDE."
#endif

// Haal de // weg om GPS-coordinaten bovenaan te tonen.
// #define GEBRUIK_GPS

constexpr uint8_t ZoomwielPin = 32;
constexpr int8_t SchermSck = 22;
constexpr int8_t SchermMosi = 21;
constexpr int8_t SchermCs = 27;
constexpr int8_t SchermDc = 26;
constexpr int8_t SchermReset = 25;

#if defined(GEBRUIK_GPS)
constexpr int8_t GpsRxPin = 16;
constexpr int8_t GpsTxPin = 17;
HardwareSerial& gpsPoort = Serial2;
#endif

#include "../kaartdisplay_gedeeld.h"
