# Kaart op het ST7789V2-display zetten

## 1. Sluit het scherm aan

Gebruik de pinlabels op de displayprint. Maak de verbindingen met de USB-kabel los. Het display gebruikt 3,3 V voor de voeding en de SPI-signalen. [Pinout van het TinyTronics-display](https://www.tinytronics.nl/nl/displays/tft/2-inch-ips-tft-display-240%2A320-pixels-spi-st7789v2)

| Scherm | NodeMCU-32S / ESP32 Dev Module | XIAO ESP32-S3 |
| --- | --- | --- |
| VCC | 3V3 | 3V3 |
| GND | GND | GND |
| SCL (SPI-klok) | GPIO22 | D8 |
| SDA (SPI-data) | GPIO21 | D10 |
| RES | GPIO25 | D9 |
| DC | GPIO26 | D3 |
| CS1 (display) | GPIO27 | GND |
| BLK (achtergrondverlichting) | 3V3 | 3V3 |
| CS2 (lettertypechip) | 3V3 | 3V3 |
| NIS (lettertypechip) | Vrij laten | Vrij laten |

### Draaiwiel op de NodeMCU-32S

Sluit het B103-draaiwiel met drie elektrische pinnen aan als potentiometer. Haal de USB-kabel los tijdens het aansluiten.

| Pin van het draaiwiel | NodeMCU-32S |
| --- | --- |
| Middelste pin (loper) | P32 / GPIO32 |
| Eerste buitenste pin | 3V3 |
| Andere buitenste pin | GND |

Draai je liever in de andere richting om in te zoomen, wissel dan de twee buitenste aansluitingen om.

## 2. Upload het programma

1. Installeer in Arduino IDE 2 het bordpakket **esp32** van Espressif. Kies **NodeMCU-32S**, **ESP32 Dev Module** of **XIAO_ESP32S3** en de bijbehorende COM-poort. [Bordpakket installeren](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)
2. Laat **Partition Scheme** op de standaardinstelling staan voor de huidige kaart van 1280 × 960 pixels. Past een groter JPEG-bestand op een ESP32 Dev Module met 4 MB flash niet in LittleFS, kies dan **No OTA (2MB APP/2MB SPIFFS)** voordat je de sketch en de kaart uploadt.
3. Installeer via **Bibliotheekbeheer** de bibliotheken **Adafruit ST7735 and ST7789 Library** en **TJpg_Decoder**, inclusief de gevraagde afhankelijkheden.
4. Open `kaartdisplay.ino` en klik op **Uploaden**.

## 3. Zet de kaart op de ESP32

1. Installeer de **LittleFS Uploader** en herstart Arduino IDE. [Uploader installeren](https://github.com/earlephilhower/arduino-littlefs-upload#installation)
2. Kies **JPEG voor ESP32** in de kaartgenerator en zet het bestand rechtstreeks in `kaartdisplay/data/`. De bestandsnaam is vrij. Bij meerdere bestanden toont de sketch de eerste leesbare JPEG die op het scherm past. Zet alleen de gewenste kaart in de map als je één specifieke kaart wilt tonen.
3. Laat de bord- en partitie-instellingen staan. Sluit de seriële monitor, druk op **Ctrl+Shift+P** en kies **Upload LittleFS to Pico/ESP8266/ESP32**. Druk na het uploaden op **RESET** of **EN**.

Een JPEG van 320 × 240 pixels vult het scherm in de breedte en neemt het minste opslagruimte in van de beschikbare exportresoluties. De sketch verkleint JPEG's van 640 × 480, 1280 × 960 en 2560 × 1920 automatisch naar 320 × 240. De uploader zet de hele `data`-map over.

## 4. Bedien de kaart

Open de seriële monitor in Arduino IDE op **115200 baud**. Typ een opdracht en druk op Enter.

| Opdracht | Actie |
| --- | --- |
| `1` t/m `8` | Toon de hele kaart op 1× of kies een zoomniveau van 2× tot en met 8×. |
| `W`, `A`, `S`, `D` | Schuif het zichtbare deel 32 pixels omhoog, links, omlaag of rechts. |
| `G` | Zet de rasterlijnen aan of uit. De RD-randlabels blijven zichtbaar. |

Kleine letters werken ook. Met het draaiwiel op de NodeMCU-32S kies je dezelfde acht zoomniveaus. Na een seriële zoomopdracht neemt het wiel de zoom weer over zodra je naar een andere wielstand draait.

Met **JPEG voor ESP32** begint het RD-raster aan. Een vak is 1.000 bij 1.000 RD-meter bij elk zoomniveau. De letters staan onderaan en de cijfers links. Het scherm tekent deze labels over de foto en werkt ze bij als je de kaart verschuift. Een blauw pijltje wijst omhoog vanuit het midden van het scherm.

Voor de kilometerlabels gebruikt de ESP32 de RD-gegevens uit **JPEG voor ESP32**. Een hogere bronresolutie geeft meer detail bij het inzoomen.
