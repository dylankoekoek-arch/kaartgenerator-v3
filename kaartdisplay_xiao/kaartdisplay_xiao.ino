#include <Arduino.h>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Kies XIAO_ESP32S3 als bord in Arduino IDE."
#endif

// Haal de // weg om GPS-coordinaten bovenaan te tonen.
// #define GEBRUIK_GPS

constexpr uint8_t ZoomwielPin = D0;
constexpr int8_t SchermSck = D8;
constexpr int8_t SchermMosi = D10;
constexpr int8_t SchermCs = -1;
constexpr int8_t SchermDc = D3;
constexpr int8_t SchermReset = D9;

#if defined(GEBRUIK_GPS)
constexpr int8_t GpsRxPin = D7;
constexpr int8_t GpsTxPin = D6;
HardwareSerial& gpsPoort = Serial1;
#endif

#include "../kaartdisplay_gedeeld.h"
