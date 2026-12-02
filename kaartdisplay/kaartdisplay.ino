#include <Adafruit_ST7789.h>
#include <LittleFS.h>
#include <SPI.h>
#include <TJpg_Decoder.h>

constexpr int8_t SchermCs = -1;  // CS1 is aangesloten op GND.
constexpr int8_t SchermDc = D3;
constexpr int8_t SchermReset = D9;
constexpr char Kaartbestand[] = "/kaart.jpg";

Adafruit_ST7789 scherm(SchermCs, SchermDc, SchermReset);

void toonFout(const char* melding) {
  scherm.fillScreen(ST77XX_BLACK);
  scherm.setCursor(10, 10);
  scherm.setTextColor(ST77XX_WHITE);
  scherm.setTextSize(2);
  scherm.println(melding);
}

bool tekenJpegBlok(int16_t x, int16_t y, uint16_t breedte, uint16_t hoogte,
                   uint16_t* pixels) {
  scherm.drawRGBBitmap(x, y, pixels, breedte, hoogte);
  return true;
}

void toonKaart() {
  if (!LittleFS.begin()) {
    toonFout("LittleFS niet geladen");
    return;
  }
  if (!LittleFS.exists(Kaartbestand)) {
    toonFout("kaart.jpg ontbreekt");
    return;
  }

  uint16_t breedte = 0;
  uint16_t hoogte = 0;
  if (TJpgDec.getFsJpgSize(&breedte, &hoogte, Kaartbestand, LittleFS) != JDR_OK) {
    toonFout("JPEG onleesbaar");
    return;
  }
  if (breedte > scherm.width() || hoogte > scherm.height()) {
    toonFout("Maximaal 320 x 240 px");
    return;
  }

  TJpgDec.setCallback(tekenJpegBlok);
  const int16_t x = (scherm.width() - breedte) / 2;
  const int16_t y = (scherm.height() - hoogte) / 2;
  if (TJpgDec.drawFsJpg(x, y, Kaartbestand, LittleFS) != JDR_OK) {
    toonFout("JPEG onleesbaar");
  }
}

void setup() {
  // Gebruik SPI zonder MISO, want D9 is de resetpin van het scherm.
  SPI.begin(D8, -1, D10, -1);
  scherm.init(240, 320);
  scherm.setRotation(1);
  scherm.fillScreen(ST77XX_BLACK);
  toonKaart();
}

void loop() {}
