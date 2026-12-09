#include <Adafruit_ST7789.h>
#include <LittleFS.h>
#include <SPI.h>
#include <TJpg_Decoder.h>
#include <ctype.h>
#include <esp32-hal-psram.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(CONFIG_IDF_TARGET_ESP32)
#include <driver/gpio.h>

constexpr uint8_t ZoomwielPin = 32;  // P32 op de NodeMCU-32S.
constexpr int8_t SchermSck = 22;
constexpr int8_t SchermMosi = 21;
constexpr int8_t SchermCs = 27;
constexpr int8_t SchermDc = 26;
constexpr int8_t SchermReset = 25;
#else  // XIAO ESP32-S3
constexpr int8_t SchermSck = D8;
constexpr int8_t SchermMosi = D10;
constexpr int8_t SchermCs = -1;  // CS1 is aangesloten op GND.
constexpr int8_t SchermDc = D3;
constexpr int8_t SchermReset = D9;
#endif

constexpr int HoogsteZoom = 16;
constexpr int VerplaatsStap = 32;
constexpr int ZichtbareKaartrand = 16;
constexpr int RdVakMeter = 100;
constexpr int LabelBreedte = 24;
constexpr int LabelHoogte = 14;
constexpr uint16_t RasterKleur = 0x7BEF;  // Grijs in RGB565.
constexpr uint16_t LabelAchtergrond = 0x10A3;
constexpr uint16_t PijlKleur = 0x249F;

Adafruit_ST7789 scherm(SchermCs, SchermDc, SchermReset);

struct RasterGegevens {
  uint16_t links;
  uint16_t boven;
  uint16_t breedte;
  uint16_t hoogte;
  uint32_t breedteMm;
  uint32_t hoogteMm;
};

struct Kaart {
  String pad;
  uint16_t breedte;
  uint16_t hoogte;
  uint8_t basisschaal;
  RasterGegevens raster;
};

struct Weergave {
  int breedte;
  int hoogte;
  int x;
  int y;
  int jpegSchaal;
};

Kaart kaart;
Weergave weergave;
int zoomNiveau = 1;
bool rasterAan = false;

uint8_t* kaartVoorbeeld = nullptr;
int voorbeeldBreedte = 0;
int voorbeeldHoogte = 0;
int voorbeeldBronBreedte = 0;
int voorbeeldBronHoogte = 0;

#if defined(CONFIG_IDF_TARGET_ESP32)
constexpr int AdcBits = 12;
constexpr int AdcPerZoom = (1 << AdcBits) / HoogsteZoom;
constexpr int WielMarge = 48;
constexpr unsigned long WielMeetinterval = 25;

int wielMeting = 0;
int wielNiveau = 1;

int initialiseerZoomwiel() {
  analogReadResolution(AdcBits);
  analogSetPinAttenuation(ZoomwielPin, ADC_11db);
  // Houd de analoge pin op nul wanneer er geen draaiwiel is aangesloten.
  gpio_pulldown_en(static_cast<gpio_num_t>(ZoomwielPin));
  wielMeting = analogRead(ZoomwielPin);
  wielNiveau = 1 + wielMeting / AdcPerZoom;
  return wielNiveau;
}

int leesZoomwiel() {
  static unsigned long vorigeMeting = 0;
  const unsigned long nu = millis();
  if (nu - vorigeMeting < WielMeetinterval) {
    return 0;
  }
  vorigeMeting = nu;
  wielMeting = (3 * wielMeting + analogRead(ZoomwielPin) + 2) / 4;

  // De marge voorkomt heen en weer springen tussen twee zoomniveaus.
  const int ondergrens = (wielNiveau - 1) * AdcPerZoom - WielMarge;
  const int bovengrens = wielNiveau * AdcPerZoom + WielMarge;
  if (wielMeting >= ondergrens && wielMeting < bovengrens) {
    return 0;
  }

  wielNiveau = 1 + wielMeting / AdcPerZoom;
  return wielNiveau;
}
#endif

void toonFout(const char* melding) {
  scherm.fillScreen(ST77XX_BLACK);
  scherm.setCursor(10, 10);
  scherm.setTextColor(ST77XX_WHITE);
  scherm.setTextSize(2);
  scherm.setTextWrap(true);
  scherm.println(melding);
  Serial.println(melding);
}

bool heeftRdKaart() {
  return kaart.raster.breedteMm != 0;
}

int schermKaartLinks() {
  return heeftRdKaart() ? LabelBreedte : 0;
}

int schermKaartOnder() {
  return scherm.height() - (heeftRdKaart() ? LabelHoogte : 0);
}

int begrensPositie(int positie, int inhoudBegin, int inhoudEinde,
                   int schermBegin, int schermEinde) {
  // Laat het kijkvenster over de rand gaan en houd de kaart terugvindbaar.
  const int overlap = min(ZichtbareKaartrand, inhoudEinde - inhoudBegin);
  return constrain(positie, schermBegin + overlap - inhoudEinde,
                   schermEinde - overlap - inhoudBegin);
}

void begrensKaartpositie() {
  int links = 0;
  int boven = 0;
  int rechts = weergave.breedte;
  int onder = weergave.hoogte;
  if (heeftRdKaart()) {
    const RasterGegevens& raster = kaart.raster;
    links = raster.links * weergave.breedte / kaart.breedte;
    boven = raster.boven * weergave.hoogte / kaart.hoogte;
    rechts = ((raster.links + raster.breedte) * weergave.breedte + kaart.breedte - 1) / kaart.breedte;
    onder = ((raster.boven + raster.hoogte) * weergave.hoogte + kaart.hoogte - 1) / kaart.hoogte;
  }
  weergave.x = begrensPositie(weergave.x, links, rechts, schermKaartLinks(), scherm.width());
  weergave.y = begrensPositie(weergave.y, boven, onder, 0, schermKaartOnder());
}

void stelZoomIn(int niveau) {
  const int middenX = scherm.width() / 2;
  const int middenY = scherm.height() / 2;
  const int breedte = (kaart.breedte / kaart.basisschaal) * niveau;
  const int hoogte = (kaart.hoogte / kaart.basisschaal) * niveau;
  int jpegSchaal = kaart.basisschaal;
  while (jpegSchaal > 1 &&
         (kaart.breedte / jpegSchaal < breedte || kaart.hoogte / jpegSchaal < hoogte)) {
    jpegSchaal /= 2;
  }
  const int x = weergave.breedte
                    ? middenX - (middenX - weergave.x) * breedte / weergave.breedte
                    : middenX - breedte / 2;
  const int y = weergave.hoogte
                    ? middenY - (middenY - weergave.y) * hoogte / weergave.hoogte
                    : middenY - hoogte / 2;
  weergave = {breedte, hoogte, x, y, jpegSchaal};
  zoomNiveau = niveau;
  begrensKaartpositie();
}

int schaalBlokgrens(int positie, int bronMaat, int doelMaat) {
  return (positie * doelMaat + bronMaat - 1) / bronMaat;
}

bool tekenJpegBlok(int16_t x, int16_t y, uint16_t breedte, uint16_t hoogte,
                   uint16_t* pixels) {
  const int bronBreedte = kaart.breedte / weergave.jpegSchaal;
  const int bronHoogte = kaart.hoogte / weergave.jpegSchaal;
  const int blokLinks = weergave.x + schaalBlokgrens(x, bronBreedte, weergave.breedte);
  const int blokBoven = weergave.y + schaalBlokgrens(y, bronHoogte, weergave.hoogte);

  // De decoder levert blokken per rij en kan stoppen zodra het scherm gevuld is.
  if (blokBoven >= scherm.height()) {
    return false;
  }
  if (bronBreedte == weergave.breedte && bronHoogte == weergave.hoogte) {
    scherm.drawRGBBitmap(blokLinks, blokBoven, pixels, breedte, hoogte);
    return true;
  }

  const int links = max(0, blokLinks);
  const int boven = max(0, blokBoven);
  const int rechts = min(int(scherm.width()),
                         weergave.x + schaalBlokgrens(x + breedte, bronBreedte, weergave.breedte));
  const int onder = min(int(scherm.height()),
                        weergave.y + schaalBlokgrens(y + hoogte, bronHoogte, weergave.hoogte));
  const int zichtBreedte = rechts - links;
  if (zichtBreedte <= 0 || onder <= boven) {
    return true;
  }

  // Gebruik minder rijen per overdracht wanneer het blok breder wordt.
  constexpr int PixelsPerOverdracht = 2048;
  static uint16_t geschaaldeRijen[PixelsPerOverdracht];
  const int rijenPerOverdracht = min(16, PixelsPerOverdracht / zichtBreedte);
  for (int startY = boven; startY < onder; startY += rijenPerOverdracht) {
    const int rijen = min(rijenPerOverdracht, onder - startY);
    for (int rij = 0; rij < rijen; ++rij) {
      const int bronY = (startY + rij - weergave.y) * bronHoogte / weergave.hoogte - y;
      for (int kolom = 0; kolom < zichtBreedte; ++kolom) {
        const int bronX = (links + kolom - weergave.x) * bronBreedte / weergave.breedte - x;
        geschaaldeRijen[rij * zichtBreedte + kolom] = pixels[bronY * breedte + bronX];
      }
    }
    scherm.drawRGBBitmap(links, startY, geschaaldeRijen, zichtBreedte, rijen);
  }
  return true;
}

void maakKolomlabel(int index, char* tekst, size_t lengte) {
  char omgekeerd[8];
  size_t aantal = 0;
  for (int nummer = index + 1; nummer > 0 && aantal < sizeof(omgekeerd); nummer = (nummer - 1) / 26) {
    omgekeerd[aantal++] = 'A' + (nummer - 1) % 26;
  }
  size_t i = 0;
  while (aantal && i + 1 < lengte) {
    tekst[i++] = omgekeerd[--aantal];
  }
  tekst[i] = '\0';
}

void tekenRdAs(bool kolommen, float begin, float einde, float afstand,
               int schermBegin, int schermEinde, int lijnBegin, int lijnEinde) {
  const float zichtbaarBegin = max(begin, float(schermBegin));
  const float zichtbaarEinde = min(einde, float(schermEinde));
  if (zichtbaarEinde <= zichtbaarBegin || lijnEinde <= lijnBegin) {
    return;
  }

  const int eerste = max(0, int(floorf((zichtbaarBegin - begin) / afstand)));
  int vorigLabelEinde = schermBegin;
  for (int index = eerste; ; ++index) {
    const float grens = begin + index * afstand;
    if (grens >= zichtbaarEinde) {
      break;
    }
    const int lijn = lroundf(grens);
    if (rasterAan && index > 0 && lijn > schermBegin && lijn < schermEinde) {
      if (kolommen) {
        scherm.drawFastVLine(lijn, lijnBegin, lijnEinde - lijnBegin, RasterKleur);
      } else {
        scherm.drawFastHLine(-lijn, lijnBegin, lijnEinde - lijnBegin, RasterKleur);
      }
    }

    char tekst[8];
    if (kolommen) {
      maakKolomlabel(index, tekst, sizeof(tekst));
    } else {
      snprintf(tekst, sizeof(tekst), "%d", index + 1);
    }
    const int tekstBreedte = strlen(tekst) * 6;
    const int labelMaat = kolommen ? tekstBreedte : 8;
    const float vakBegin = max(zichtbaarBegin, grens);
    const float vakEinde = min(zichtbaarEinde, grens + afstand);
    const int centrum = constrain(int(lroundf((vakBegin + vakEinde) / 2)),
                                  schermBegin + labelMaat / 2,
                                  schermEinde - (labelMaat + 1) / 2);
    const int labelBegin = centrum - labelMaat / 2;
    if (labelBegin < vorigLabelEinde) {
      continue;
    }
    vorigLabelEinde = labelBegin + labelMaat + 2;
    if (kolommen) {
      scherm.setCursor(labelBegin, schermKaartOnder() + (LabelHoogte - 8) / 2);
    } else {
      scherm.setCursor((LabelBreedte - tekstBreedte) / 2, -centrum - 4);
    }
    scherm.print(tekst);
  }
}

void tekenRdRaster() {
  const RasterGegevens& raster = kaart.raster;
  const float schaalX = float(weergave.breedte) / kaart.breedte;
  const float schaalY = float(weergave.hoogte) / kaart.hoogte;
  const float links = weergave.x + raster.links * schaalX;
  const float boven = weergave.y + raster.boven * schaalY;
  const float rechts = links + raster.breedte * schaalX;
  const float onder = boven + raster.hoogte * schaalY;
  const float afstandX = (rechts - links) * (RdVakMeter * 1000.0f / raster.breedteMm);
  const float afstandY = (onder - boven) * (RdVakMeter * 1000.0f / raster.hoogteMm);

  scherm.fillRect(0, 0, LabelBreedte, scherm.height(), LabelAchtergrond);
  scherm.fillRect(LabelBreedte, schermKaartOnder(), scherm.width() - LabelBreedte,
                  LabelHoogte, LabelAchtergrond);
  scherm.setTextSize(1);
  scherm.setTextColor(ST77XX_WHITE);
  scherm.setTextWrap(false);
  tekenRdAs(true, links, rechts, afstandX, schermKaartLinks(), scherm.width(),
            max(0, int(ceilf(boven))), min(schermKaartOnder(), int(ceilf(onder))));
  // Voor rijen loopt de as in RD-richting van onder naar boven.
  tekenRdAs(false, -onder, -boven, afstandY, -schermKaartOnder(), 0,
            max(schermKaartLinks(), int(ceilf(links))), min(int(scherm.width()), int(ceilf(rechts))));
}

void tekenPijl() {
  const int middenX = scherm.width() / 2;
  const int middenY = scherm.height() / 2;
  scherm.fillTriangle(middenX, middenY - 7, middenX - 5, middenY + 5,
                      middenX + 5, middenY + 5, PijlKleur);
  scherm.drawTriangle(middenX, middenY - 7, middenX - 5, middenY + 5,
                      middenX + 5, middenY + 5, ST77XX_BLACK);
}

void tekenKaartlagen() {
  if (heeftRdKaart()) {
    tekenRdRaster();
  }
  tekenPijl();
}

bool bewaarVoorbeeldBlok(int16_t x, int16_t y, uint16_t breedte, uint16_t hoogte,
                         uint16_t* pixels) {
  const int links = schaalBlokgrens(x, voorbeeldBronBreedte, voorbeeldBreedte);
  const int boven = schaalBlokgrens(y, voorbeeldBronHoogte, voorbeeldHoogte);
  const int rechts = min(voorbeeldBreedte,
                         schaalBlokgrens(x + breedte, voorbeeldBronBreedte, voorbeeldBreedte));
  const int onder = min(voorbeeldHoogte,
                        schaalBlokgrens(y + hoogte, voorbeeldBronHoogte, voorbeeldHoogte));
  for (int doelY = boven; doelY < onder; ++doelY) {
    const int bronY = doelY * voorbeeldBronHoogte / voorbeeldHoogte - y;
    uint8_t* doel = kaartVoorbeeld + doelY * voorbeeldBreedte;
    for (int doelX = links; doelX < rechts; ++doelX) {
      const int bronX = doelX * voorbeeldBronBreedte / voorbeeldBreedte - x;
      const uint16_t kleur = pixels[bronY * breedte + bronX];
      // RGB565 naar RGB332 voor één byte per kaartpixel.
      doel[doelX] = ((kleur >> 8) & 0xE0) | ((kleur >> 6) & 0x1C) | ((kleur >> 3) & 0x03);
    }
  }
  return true;
}

bool laadKaartInGeheugen(int schaal, int breedte, int hoogte, bool gebruikPsram) {
  if (breedte == 0 || hoogte == 0) return false;

  const size_t aantalPixels = size_t(breedte) * hoogte;
  kaartVoorbeeld = static_cast<uint8_t*>(
      gebruikPsram ? ps_malloc(aantalPixels)
                   : heap_caps_malloc(aantalPixels, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (!kaartVoorbeeld) return false;

  voorbeeldBreedte = breedte;
  voorbeeldHoogte = hoogte;
  voorbeeldBronBreedte = kaart.breedte / schaal;
  voorbeeldBronHoogte = kaart.hoogte / schaal;

  TJpgDec.setJpgScale(schaal);
  TJpgDec.setCallback(bewaarVoorbeeldBlok);
  const JRESULT resultaat = TJpgDec.drawFsJpg(0, 0, kaart.pad, LittleFS);
  TJpgDec.setCallback(tekenJpegBlok);
  if (resultaat == JDR_OK) {
    Serial.printf("Kaart in %s: %d x %d pixels\n", gebruikPsram ? "PSRAM" : "RAM",
                  voorbeeldBreedte, voorbeeldHoogte);
    return true;
  }

  free(kaartVoorbeeld);
  kaartVoorbeeld = nullptr;
  return false;
}

bool laadKaartVoorbeeld() {
  if (psramFound() && laadKaartInGeheugen(1, kaart.breedte, kaart.hoogte, true)) return true;

  // De JPEG-decoder biedt alleen stappen van 2x. Bewaar zo nodig een tussenmaat.
  constexpr size_t ReserveBytes = 16 * 1024;
  const size_t vrijBlok = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (kaart.basisschaal > 1 && vrijBlok > ReserveBytes) {
    const int schaal = kaart.basisschaal / 2;
    const int bronBreedte = kaart.breedte / schaal;
    const int bronHoogte = kaart.hoogte / schaal;
    const size_t budget = vrijBlok - ReserveBytes;
    const int breedte = min(bronBreedte, int(sqrt(double(budget) * bronBreedte / bronHoogte)));
    const int hoogte = breedte * bronHoogte / bronBreedte;
    if (breedte > kaart.breedte / kaart.basisschaal && hoogte > kaart.hoogte / kaart.basisschaal &&
        laadKaartInGeheugen(schaal, breedte, hoogte, false)) return true;
  }

  for (int schaal = kaart.basisschaal; schaal <= 8; schaal *= 2) {
    if (laadKaartInGeheugen(schaal, kaart.breedte / schaal, kaart.hoogte / schaal, false)) return true;
  }
  return false;
}

void tekenKaartVoorbeeld() {
  // Op het 320 × 240-scherm sturen we het beeld in één SPI-transactie.
  const int breedte = scherm.width();
  const int hoogte = scherm.height();
  int bronKolommen[320];
  uint16_t rij[320];
  uint16_t palet[256];
  for (int i = 0; i < 256; ++i) {
    const int rood = i >> 5;
    const int groen = (i >> 2) & 7;
    const int blauw = i & 3;
    palet[i] = scherm.color565(rood * 255 / 7, groen * 255 / 7, blauw * 255 / 3);
  }
  for (int x = 0; x < breedte; ++x) {
    const int beeldX = x - weergave.x;
    bronKolommen[x] = beeldX >= 0 && beeldX < weergave.breedte
        ? beeldX * voorbeeldBreedte / weergave.breedte : -1;
  }

  scherm.startWrite();
  scherm.setAddrWindow(0, 0, breedte, hoogte);
  for (int y = 0; y < hoogte; ++y) {
    const int beeldY = y - weergave.y;
    if (beeldY < 0 || beeldY >= weergave.hoogte) {
      for (int x = 0; x < breedte; ++x) rij[x] = ST77XX_BLACK;
    } else {
      const int bronY = beeldY * voorbeeldHoogte / weergave.hoogte;
      const uint8_t* bronRij = kaartVoorbeeld + bronY * voorbeeldBreedte;
      for (int x = 0; x < breedte; ++x) {
        const int bronX = bronKolommen[x];
        rij[x] = bronX < 0 ? ST77XX_BLACK : palet[bronRij[bronX]];
      }
    }
    scherm.writePixels(rij, breedte);
  }
  scherm.endWrite();
  tekenKaartlagen();
}

bool tekenKaart(bool wisScherm) {
  if (wisScherm) {
    scherm.fillScreen(ST77XX_BLACK);
  }
  TJpgDec.setJpgScale(weergave.jpegSchaal);
  const JRESULT resultaat = TJpgDec.drawFsJpg(0, 0, kaart.pad, LittleFS);
  if (resultaat != JDR_OK && resultaat != JDR_INTR) {
    return false;
  }
  tekenKaartlagen();
  return true;
}

uint16_t leesGroteEndian16(const uint8_t* bytes) {
  return (uint16_t(bytes[0]) << 8) | bytes[1];
}

uint32_t leesGroteEndian32(const uint8_t* bytes) {
  return (uint32_t(leesGroteEndian16(bytes)) << 16) | leesGroteEndian16(bytes + 2);
}

RasterGegevens leesRasterGegevens(const String& pad, uint16_t jpegBreedte, uint16_t jpegHoogte) {
  constexpr char Handtekening[] = "RDGRID1";
  uint8_t start[2];
  File afbeelding = LittleFS.open(pad);
  if (!afbeelding || afbeelding.read(start, sizeof(start)) != sizeof(start) ||
      leesGroteEndian16(start) != 0xFFD8) {
    return {};
  }

  // Zoek het APP15-blok tussen de toepassingsblokken voor de beeldgegevens.
  uint8_t marker[4];
  while (afbeelding.read(marker, sizeof(marker)) == sizeof(marker) &&
         marker[0] == 0xFF && marker[1] >= 0xE0 && marker[1] <= 0xEF) {
    const uint16_t lengte = leesGroteEndian16(marker + 2);
    if (lengte < 2) {
      break;
    }
    uint8_t blok[24];
    if (marker[1] != 0xEF || lengte != sizeof(blok) + 2) {
      if (!afbeelding.seek(afbeelding.position() + lengte - 2)) {
        break;
      }
      continue;
    }
    if (afbeelding.read(blok, sizeof(blok)) != sizeof(blok) ||
        memcmp(blok, Handtekening, sizeof(Handtekening)) != 0) {
      continue;
    }

    const uint8_t* data = blok + sizeof(Handtekening);
    const RasterGegevens raster = {
      leesGroteEndian16(data), leesGroteEndian16(data + 2),
      leesGroteEndian16(data + 4), leesGroteEndian16(data + 6),
      leesGroteEndian32(data + 8), leesGroteEndian32(data + 12)
    };
    if (raster.breedte && raster.hoogte && raster.breedteMm && raster.hoogteMm &&
        raster.links + raster.breedte <= jpegBreedte && raster.boven + raster.hoogte <= jpegHoogte) {
      return raster;
    }
  }
  return {};
}

constexpr int TegelMaat = 64;
constexpr int TegelPixels = TegelMaat * TegelMaat;
constexpr int MaxTegelsInRam = 24;
constexpr int MaxTegelBytes = 8192;
constexpr uint32_t TegelKopBytes = 28;
constexpr int TegelSchalen[] = {1, 2, 4, 8};

File tegelBestand;
uint32_t tegelDataBegin = 0;
uint32_t tegelJpegKopBytes = 0;
uint8_t* tegelPixels = nullptr;
uint8_t* tegelJpeg = nullptr;
uint8_t* tegelDoel = nullptr;
int aantalCacheTegels = 0;
uint16_t tegelPalet[256];
struct TegelCacheplek {
  int index = -1;
  uint32_t laatstGebruikt = 0;
};
TegelCacheplek tegelCache[MaxTegelsInRam];
uint32_t tegelGebruik = 0;

int aantalTegels(int pixels) {
  return (pixels + TegelMaat - 1) / TegelMaat;
}

int eersteTegel(int breedte, int hoogte, int schaal) {
  int begin = 0;
  for (int stap : TegelSchalen) {
    if (stap == schaal) break;
    begin += aantalTegels(breedte / stap) * aantalTegels(hoogte / stap);
  }
  return begin;
}

bool leesTegelkaart(File& bestand, const String& pad) {
  uint8_t kop[TegelKopBytes];
  if (bestand.read(kop, sizeof(kop)) != sizeof(kop) || memcmp(kop, "RDTILE1", 8) != 0) {
    return false;
  }
  const int breedte = leesGroteEndian16(kop + 8);
  const int hoogte = leesGroteEndian16(kop + 10);
  if (breedte < 8 || hoogte < 8 || breedte > 2560 || hoogte > 1920) return false;

  const RasterGegevens raster = {
    leesGroteEndian16(kop + 12), leesGroteEndian16(kop + 14),
    leesGroteEndian16(kop + 16), leesGroteEndian16(kop + 18),
    leesGroteEndian32(kop + 20), leesGroteEndian32(kop + 24)
  };
  if (!raster.breedte || !raster.hoogte || !raster.breedteMm || !raster.hoogteMm ||
      raster.links + raster.breedte > breedte || raster.boven + raster.hoogte > hoogte) {
    return false;
  }

  // De index bevat de startpositie van elke JPEG en eindigt met de bestandsgrootte.
  const int totaal = eersteTegel(breedte, hoogte, 16);
  const uint32_t indexEinde = TegelKopBytes + 4 * (totaal + 1);
  uint8_t offset[4];
  if (bestand.size() <= indexEinde || bestand.read(offset, sizeof(offset)) != sizeof(offset)) {
    return false;
  }
  const uint32_t dataBegin = leesGroteEndian32(offset);
  if (dataBegin < indexEinde || dataBegin - indexEinde > 1024 || dataBegin >= bestand.size() ||
      !bestand.seek(indexEinde - 4) || bestand.read(offset, sizeof(offset)) != sizeof(offset) ||
      leesGroteEndian32(offset) != bestand.size()) return false;
  const uint32_t kopBytes = dataBegin - indexEinde;

  tegelJpeg = static_cast<uint8_t*>(malloc(MaxTegelBytes + kopBytes));
  if (!tegelJpeg) {
    Serial.println("Te weinig RAM voor JPEG-tegelbuffer.");
    return false;
  }
  if (kopBytes && (kopBytes < 2 || bestand.read(tegelJpeg, kopBytes) != kopBytes ||
                   leesGroteEndian16(tegelJpeg) != 0xFFD8)) {
    free(tegelJpeg);
    tegelJpeg = nullptr;
    return false;
  }
  constexpr size_t ReserveBytes = 12 * 1024;
  const size_t vrij = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (vrij > ReserveBytes) {
    aantalCacheTegels = min(MaxTegelsInRam, int((vrij - ReserveBytes) / TegelPixels));
  }
  if (aantalCacheTegels) {
    tegelPixels = static_cast<uint8_t*>(
        heap_caps_malloc(aantalCacheTegels * TegelPixels, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  }
  if (!tegelPixels) {
    Serial.println("Te weinig RAM voor tegelcache.");
    free(tegelJpeg);
    tegelJpeg = nullptr;
    return false;
  }

  uint8_t basisschaal = 1;
  while (breedte / basisschaal > scherm.width() || hoogte / basisschaal > scherm.height()) {
    basisschaal *= 2;
  }
  kaart = {pad, uint16_t(breedte), uint16_t(hoogte), basisschaal, raster};
  tegelBestand = bestand;
  tegelDataBegin = dataBegin;
  tegelJpegKopBytes = kopBytes;
  for (int i = 0; i < 256; ++i) {
    tegelPalet[i] = scherm.color565((i >> 5) * 255 / 7, ((i >> 2) & 7) * 255 / 7,
                                   (i & 3) * 255 / 3);
  }
  Serial.printf("Tegelkaart: %d x %d pixels | %d tegels in RAM\n",
                breedte, hoogte, aantalCacheTegels);
  return true;
}

bool bewaarTegelBlok(int16_t x, int16_t y, uint16_t breedte, uint16_t hoogte, uint16_t* pixels) {
  if (x < 0 || y < 0 || x + breedte > TegelMaat || y + hoogte > TegelMaat) return false;
  for (int rij = 0; rij < hoogte; ++rij) {
    uint8_t* doel = tegelDoel + (y + rij) * TegelMaat + x;
    for (int kolom = 0; kolom < breedte; ++kolom) {
      const uint16_t kleur = pixels[rij * breedte + kolom];
      doel[kolom] = ((kleur >> 8) & 0xE0) | ((kleur >> 6) & 0x1C) | ((kleur >> 3) & 3);
    }
  }
  return true;
}

uint8_t* laadTegel(int index, bool alleenCache) {
  int vervang = 0;
  for (int i = 0; i < aantalCacheTegels; ++i) {
    if (tegelCache[i].index == index) {
      tegelCache[i].laatstGebruikt = tegelGebruik;
      return tegelPixels + i * TegelPixels;
    }
    if (tegelCache[i].laatstGebruikt < tegelCache[vervang].laatstGebruikt) vervang = i;
  }
  if (alleenCache) return nullptr;

  uint8_t grenzen[8];
  if (!tegelBestand.seek(TegelKopBytes + 4 * index) ||
      tegelBestand.read(grenzen, sizeof(grenzen)) != sizeof(grenzen)) return nullptr;
  const uint32_t begin = leesGroteEndian32(grenzen);
  const uint32_t einde = leesGroteEndian32(grenzen + 4);
  if (begin < tegelDataBegin || einde <= begin || einde > tegelBestand.size() ||
      einde - begin < 2 || einde - begin > MaxTegelBytes || !tegelBestand.seek(begin)) return nullptr;
  uint8_t* tegelData = tegelJpeg + tegelJpegKopBytes;
  if (tegelBestand.read(tegelData, einde - begin) != einde - begin) return nullptr;
  const bool heeftEigenKop = leesGroteEndian16(tegelData) == 0xFFD8;
  if (!heeftEigenKop && !tegelJpegKopBytes) return nullptr;
  const uint8_t* jpeg = heeftEigenKop ? tegelData : tegelJpeg;
  const uint32_t jpegBytes = einde - begin + (heeftEigenKop ? 0 : tegelJpegKopBytes);

  tegelCache[vervang] = {};
  tegelDoel = tegelPixels + vervang * TegelPixels;
  memset(tegelDoel, 0, TegelPixels);
  TJpgDec.setJpgScale(1);
  TJpgDec.setCallback(bewaarTegelBlok);
  if (TJpgDec.drawJpg(0, 0, jpeg, jpegBytes) != JDR_OK) return nullptr;
  tegelCache[vervang] = {index, tegelGebruik};
  return tegelDoel;
}

void tekenTegel(const uint8_t* tegel, int bronX, int bronY, int bronBreedte, int bronHoogte) {
  const int links = max(0, weergave.x + schaalBlokgrens(bronX, bronBreedte, weergave.breedte));
  const int boven = max(0, weergave.y + schaalBlokgrens(bronY, bronHoogte, weergave.hoogte));
  const int rechts = min(int(scherm.width()), weergave.x +
      schaalBlokgrens(min(bronX + TegelMaat, bronBreedte), bronBreedte, weergave.breedte));
  const int onder = min(int(scherm.height()), weergave.y +
      schaalBlokgrens(min(bronY + TegelMaat, bronHoogte), bronHoogte, weergave.hoogte));
  if (links >= rechts || boven >= onder) return;
  if (!tegel) {
    scherm.fillRect(links, boven, rechts - links, onder - boven, ST77XX_BLACK);
    return;
  }

  int kolommen[320];
  uint16_t rij[320];
  for (int x = links; x < rechts; ++x) {
    kolommen[x - links] = (x - weergave.x) * bronBreedte / weergave.breedte - bronX;
  }
  scherm.startWrite();
  scherm.setAddrWindow(links, boven, rechts - links, onder - boven);
  for (int y = boven; y < onder; ++y) {
    const int tegelY = (y - weergave.y) * bronHoogte / weergave.hoogte - bronY;
    const uint8_t* bronRij = tegel + tegelY * TegelMaat;
    for (int x = 0; x < rechts - links; ++x) rij[x] = tegelPalet[bronRij[kolommen[x]]];
    scherm.writePixels(rij, rechts - links);
  }
  scherm.endWrite();
}

void tekenTegelkaart() {
  int schaal = 1;
  while (schaal < kaart.basisschaal && (kaart.breedte / schaal > weergave.breedte ||
         kaart.hoogte / schaal > weergave.hoogte)) schaal *= 2;
  const int bronBreedte = kaart.breedte / schaal;
  const int bronHoogte = kaart.hoogte / schaal;
  const int schermBreedte = scherm.width();
  const int schermHoogte = scherm.height();
  const int links = constrain(weergave.x, 0, schermBreedte);
  const int boven = constrain(weergave.y, 0, schermHoogte);
  const int rechts = constrain(weergave.x + weergave.breedte, 0, schermBreedte);
  const int onder = constrain(weergave.y + weergave.hoogte, 0, schermHoogte);

  if (boven) scherm.fillRect(0, 0, schermBreedte, boven, ST77XX_BLACK);
  if (onder < schermHoogte) scherm.fillRect(0, onder, schermBreedte, schermHoogte - onder, ST77XX_BLACK);
  if (links) scherm.fillRect(0, boven, links, onder - boven, ST77XX_BLACK);
  if (rechts < schermBreedte) scherm.fillRect(rechts, boven, schermBreedte - rechts, onder - boven, ST77XX_BLACK);

  if (links < rechts && boven < onder) {
    const int kolommen = aantalTegels(bronBreedte);
    const int eerste = eersteTegel(kaart.breedte, kaart.hoogte, schaal);
    const int vanX = (links - weergave.x) * bronBreedte / weergave.breedte / TegelMaat;
    const int totX = (rechts - 1 - weergave.x) * bronBreedte / weergave.breedte / TegelMaat;
    const int vanY = (boven - weergave.y) * bronHoogte / weergave.hoogte / TegelMaat;
    const int totY = (onder - 1 - weergave.y) * bronHoogte / weergave.hoogte / TegelMaat;
    bool getekend[6][7] = {};
    ++tegelGebruik;
    // Teken cachetreffers eerst, zodat nieuwe tegels die niet verdringen.
    for (bool alleenCache : {true, false}) {
      for (int y = vanY; y <= totY; ++y) {
        for (int x = vanX; x <= totX; ++x) {
          bool& klaar = getekend[y - vanY][x - vanX];
          if (klaar) continue;
          const uint8_t* tegel = laadTegel(eerste + y * kolommen + x, alleenCache);
          if (!tegel && alleenCache) continue;
          tekenTegel(tegel, x * TegelMaat, y * TegelMaat, bronBreedte, bronHoogte);
          klaar = true;
        }
      }
    }
  }
  tekenKaartlagen();
}

void laadKaart(int beginZoom) {
  if (!LittleFS.begin()) {
    toonFout("LittleFS niet geladen");
    return;
  }
  File hoofdmap = LittleFS.open("/");
  if (!hoofdmap || !hoofdmap.isDirectory()) {
    toonFout("LittleFS onleesbaar");
    return;
  }

  bool tegelbestandGevonden = false;
  for (File bestand = hoofdmap.openNextFile(); bestand; bestand = hoofdmap.openNextFile()) {
    if (bestand.isDirectory()) continue;

    const String kaartpad = bestand.path();
    if (leesTegelkaart(bestand, kaartpad)) {
      rasterAan = true;
      weergave = {};
      stelZoomIn(beginZoom);
      tekenTegelkaart();
      return;
    }
    if (kaartpad.endsWith(".rdmap")) {
      tegelbestandGevonden = true;
      Serial.printf("Tegelbestand onbruikbaar: %s (%lu bytes)\n", kaartpad.c_str(),
                    static_cast<unsigned long>(bestand.size()));
    }
  }

  Serial.println(tegelbestandGevonden ? "Geen leesbare tegelkaart in LittleFS."
                                     : "Geen tegelkaart gevonden in LittleFS.");
  hoofdmap.rewindDirectory();
  TJpgDec.setCallback(tekenJpegBlok);
  const char* foutmelding = "Geen bruikbare kaart";
  for (File bestand = hoofdmap.openNextFile(); bestand; bestand = hoofdmap.openNextFile()) {
    if (bestand.isDirectory()) continue;

    const String kaartpad = bestand.path();
    bestand.close();
    uint16_t breedte = 0;
    uint16_t hoogte = 0;
    if (TJpgDec.getFsJpgSize(&breedte, &hoogte, kaartpad, LittleFS) != JDR_OK) {
      continue;
    }

    uint8_t schaal = 1;
    while (schaal < 8 &&
           (breedte / schaal > scherm.width() || hoogte / schaal > scherm.height())) {
      schaal *= 2;
    }
    const int passendeBreedte = breedte / schaal;
    const int passendeHoogte = hoogte / schaal;
    if (passendeBreedte == 0 || passendeHoogte == 0 ||
        passendeBreedte > scherm.width() || passendeHoogte > scherm.height()) {
      foutmelding = "Kies JPEG 320 x 240";
      continue;
    }

    Serial.printf("JPEG-weergave: %s\n", kaartpad.c_str());
    kaart = {kaartpad, breedte, hoogte, schaal, leesRasterGegevens(kaartpad, breedte, hoogte)};
    rasterAan = heeftRdKaart();
    weergave = {};
    stelZoomIn(beginZoom);
    if (laadKaartVoorbeeld()) {
      tekenKaartVoorbeeld();
      return;
    }
    if (tekenKaart(true)) {
      Serial.println("Geen kaartbuffer beschikbaar. De kaart wordt rechtstreeks uit JPEG getekend.");
      return;
    }
  }

  kaart.pad = "";
  toonFout(foutmelding);
}

void setup() {
  Serial.begin(115200);
  Serial.println("Kaartdisplay: tegelkaart heeft voorrang.");
  SPI.begin(SchermSck, -1, SchermMosi, SchermCs);
  scherm.init(240, 320);
  scherm.setRotation(1);
  int beginZoom = 1;
#if defined(CONFIG_IDF_TARGET_ESP32)
  beginZoom = initialiseerZoomwiel();
#endif
  laadKaart(beginZoom);
  Serial.printf("1 t/m %d: zoom | W, A, S, D: bewegen | G: raster\n", HoogsteZoom);
}

int leesSerieleOpdracht(int& gevraagdeZoom) {
  constexpr unsigned long PauzeNaCijferMs = 50;
  static int zoomInvoer = -1;
  static unsigned long laatsteCijfer = 0;

  int volgend = Serial.peek();
  while (volgend >= '0' && volgend <= '9') {
    // Stop met optellen zodra het getal buiten bereik ligt.
    if (zoomInvoer <= HoogsteZoom) {
      zoomInvoer = max(0, zoomInvoer) * 10 + volgend - '0';
    }
    Serial.read();
    laatsteCijfer = millis();
    volgend = Serial.peek();
  }

  if (zoomInvoer >= 0) {
    // Ook invoer zonder regeleinde werkt na een korte pauze.
    if (volgend < 0 && millis() - laatsteCijfer < PauzeNaCijferMs) return 0;
    if (zoomInvoer >= 1 && zoomInvoer <= HoogsteZoom) {
      gevraagdeZoom = zoomInvoer;
    } else {
      Serial.printf("Kies een zoomniveau van 1 t/m %d.\n", HoogsteZoom);
    }
    zoomInvoer = -1;
    return 0;
  }

  return volgend < 0 ? 0 : tolower(Serial.read());
}

void loop() {
  int wielZoom = 0;
#if defined(CONFIG_IDF_TARGET_ESP32)
  wielZoom = leesZoomwiel();
#endif
  int serieleZoom = 0;
  const int opdracht = leesSerieleOpdracht(serieleZoom);
  if (kaart.pad.isEmpty() || (!opdracht && !serieleZoom && !wielZoom)) {
    return;
  }

  const int oudeZoom = zoomNiveau;
  const int oudeX = weergave.x;
  const int oudeY = weergave.y;
  if (serieleZoom) {
    stelZoomIn(serieleZoom);
  } else {
    if (wielZoom && wielZoom != zoomNiveau) {
      stelZoomIn(wielZoom);
    }
    switch (opdracht) {
      case 'w':
        weergave.y += VerplaatsStap;
        break;
      case 'a':
        weergave.x += VerplaatsStap;
        break;
      case 's':
        weergave.y -= VerplaatsStap;
        break;
      case 'd':
        weergave.x -= VerplaatsStap;
        break;
      case 'g':
        if (heeftRdKaart()) {
          rasterAan = !rasterAan;
        } else {
          Serial.println("Kies JPEG voor ESP32 voor het 100 m-raster.");
          if (!wielZoom) return;
        }
        break;
      default:
        if (!wielZoom) return;
        break;
    }
  }

  begrensKaartpositie();
  if (zoomNiveau != oudeZoom || weergave.x != oudeX || weergave.y != oudeY || (opdracht == 'g' && heeftRdKaart())) {
    if (tegelBestand) {
      tekenTegelkaart();
    } else if (kaartVoorbeeld) {
      tekenKaartVoorbeeld();
    } else if (!tekenKaart(true)) {
      toonFout("JPEG onleesbaar");
      return;
    }
  }

  Serial.printf("Zoom %dx | x=%d y=%d | raster %s\n", zoomNiveau, max(0, -weergave.x),
                max(0, -weergave.y), rasterAan ? "aan" : "uit");
}
