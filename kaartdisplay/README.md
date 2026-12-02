# Kaart op het display zetten



## 1\. Sluit het scherm aan

|Scherm|XIAO ESP32-S3|
|-|-|
|VCC|3V3|
|GND en CS1|GND|
|SCL|D8|
|SDA|D10|
|RES|D9|
|DC|D3|
|CS2|3V3|
|||

## 2\. Upload het programma

1. Installeer in Arduino IDE 2 het bordpakket **esp32** van Espressif. Kies **XIAO\_ESP32S3**, de COM-poort van de XIAO en het standaard **Partition Scheme**. [Bordpakket installeren](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)
2. Installeer via **Bibliotheekbeheer** de bibliotheken **Adafruit ST7735 and ST7789 Library** en **TJpg\_Decoder**. Laat Arduino IDE ook de gevraagde afhankelijkheden installeren.
3. Open `kaartdisplay.ino` en klik op **Uploaden**.

## 3\. Zet de kaart op de XIAO

1. Installeer de **LittleFS Uploader** en herstart Arduino IDE. [Uploader installeren](https://github.com/earlephilhower/arduino-littlefs-upload#installation)
2. De voorbeeldkaart staat in `data/kaart.jpg`. Kies in de kaartgenerator **JPEG** en download de luchtfoto of straatkaart als `kaart.jpg` van **320 × 240 pixels**. Vervang daarmee `data/kaart.jpg`.
3. Druk op **Ctrl+Shift+P**, kies **Upload LittleFS to Pico/ESP8266/ESP32** en druk daarna op **Reset** op de XIAO.

De uploader zet de hele `data`-map over.
