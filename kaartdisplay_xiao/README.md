# Kaartdisplay op de XIAO ESP32S3

Open `kaartdisplay_xiao.ino` in Arduino IDE. Deze sketch is gemaakt voor de standaard Seeed Studio XIAO ESP32S3 met 8 MB flash en 8 MB PSRAM. Hij leest JPG en tegelkaarten uit LittleFS. De kaartcode staat in `kaartdisplay_gedeeld.h`, één map hoger, en wordt ook door de NodeMCU-sketch gebruikt.

## Aansluiten

Haal de USB-kabel los terwijl je de draden aansluit. Verbind de massa's met elkaar. Gebruik de labels `D0` tot en met `D10` op de XIAO.

| ST7789V2-display | XIAO ESP32S3 |
| --- | --- |
| `VCC`, `BLK` en `CS2` | `3V3` |
| `GND` en `CS1` | `GND` |
| `SCL` (SPI-klok) | `D8` (GPIO7) |
| `SDA` (SPI-data) | `D10` (GPIO9) |
| `RES` | `D9` (GPIO8) |
| `DC` | `D3` (GPIO4) |
| `NIS` | Vrijlaten |

Verbind de middelste pin van het B103-draaiwiel met `D0` (GPIO1). Verbind de buitenste pinnen met `3V3` en `GND`. Als je in de andere richting wilt inzoomen, wissel je de buitenste draden om.

**GPS optioneel.** Verbind op de GY-GPSV3-NEO-M8N `VCC` met `3V3`, `GND` met `GND` en `TX` met `D7` (GPIO44). De GPS-`RX` kan vrij blijven. Voor configuratie kun je die aansluiten op `D6` (GPIO43). Haal de `//` voor `#define GEBRUIK_GPS` weg om de breedte- en lengtegraad bovenaan te tonen.

[Seeed-pinout en geheugenspecificaties](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/#hardware-overview) · [ST7789V2-pinout](https://www.tinytronics.nl/nl/displays/tft/2-inch-ips-tft-display-240%2A320-pixels-spi-st7789v2) · [GNSS-module](https://www.tinytronics.nl/nl/communicatie-en-signalen/draadloos/gps/modules/gy-gpsv3-neo-m8n-gnss-gps-module)

## Uploaden en testen

1. Kies **XIAO_ESP32S3**, **USB CDC On Boot → Enabled** en **PSRAM → OPI PSRAM**. Gebruik de standaardpartitie van 8 MB flash met 1,5 MB voor bestanden.
2. Gebruik de Arduino-bibliotheken **Adafruit ST7735 and ST7789 Library** en **TJpg_Decoder**. Compileer en upload de sketch via USB.
3. Zet een JPG of tegelkaart in de map `data/` naast de sketch. Maak de map zo nodig aan. Sluit de seriële monitor en kies via **Ctrl+Shift+P** de opdracht **Upload LittleFS to Pico/ESP8266/ESP32**. Druk daarna op **RESET**. Houd voor een andere kaart één JPG of tegelkaart in die map.
4. Met het draaiwiel of de toetsen `1` t/m `16` kies je de zoom. Gebruik `W/A/S/D` om te schuiven en `G` voor het raster in de seriële monitor op 115200 baud.

## Naar een punt springen

Kies in de seriële monitor een regeleinde zoals **New Line** en stuur `P 125 80`. Dat zet de punt van de blauwe pijl op 125 meter naar rechts en 80 meter omhoog vanaf linksonder in het kaartvlak. `0 0` is de linkeronderhoek van de geëxporteerde rechthoek. Die kan buiten de rode veldgrens liggen. De kaart behoudt het zoomniveau. Een punt buiten de kaartgrenzen wordt geweigerd. Gebruik bij decimalen een punt.
