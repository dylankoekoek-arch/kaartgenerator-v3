#pragma once

#include <Adafruit_ST7789.h>
#include <LittleFS.h>
#include <SPI.h>
#include <TJpg_Decoder.h>
#include <ctype.h>
#include <driver/gpio.h>
#include <esp32-hal-psram.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(GEBRUIK_GPS)
constexpr int GpsRegelHoogte = 14;
constexpr unsigned long GpsTimeoutMs = 3000;
constexpr size_t GpsRegelLengte = 40;

char gpsRegel[GpsRegelLengte] = "GPS: wacht op data";
void tekenGpsRegel(Adafruit_GFX& doel);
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
constexpr int PijlpuntBovenMidden = 7;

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
bool jpegVoorbeeldHerstellen = false;

constexpr uint32_t JpegInternGeheugen = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr uint32_t JpegExternGeheugen = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
constexpr size_t JpegWerkruimte = 16 * 1024;

class JpegSchermbuffer : public Adafruit_GFX {
 public:
  static constexpr int Breedte = 320;
  static constexpr int Hoogte = 240;
  static constexpr size_t Bytes = size_t(Breedte) * Hoogte * sizeof(uint16_t);

  JpegSchermbuffer() : Adafruit_GFX(Breedte, Hoogte) {}

  bool reserveer(uint32_t geheugen) {
    // Meerdere delen maken ook RAM bruikbaar dat over verschillende blokken is verdeeld.
    for (uint16_t*& deel : delen) {
      deel = static_cast<uint16_t*>(heap_caps_calloc(PixelsPerDeel, sizeof(uint16_t), geheugen));
      if (!deel) {
        geefVrij();
        return false;
      }
    }
    return true;
  }

  void geefVrij() {
    for (uint16_t*& deel : delen) {
      free(deel);
      deel = nullptr;
    }
  }

  bool actief() const { return delen[0] != nullptr; }

  uint16_t* rij(int y) {
    return delen[y / RijenPerDeel] + (y % RijenPerDeel) * Breedte;
  }

  void drawPixel(int16_t x, int16_t y, uint16_t kleur) override {
    if (x >= 0 && x < Breedte && y >= 0 && y < Hoogte) rij(y)[x] = kleur;
  }

  void toon() {
    scherm.startWrite();
    scherm.setAddrWindow(0, 0, Breedte, Hoogte);
    for (uint16_t* deel : delen) {
      scherm.writePixels(deel, PixelsPerDeel);
    }
    scherm.endWrite();
  }

 private:
  static constexpr int RijenPerDeel = 8;
  static constexpr int PixelsPerDeel = Breedte * RijenPerDeel;
  uint16_t* delen[Hoogte / RijenPerDeel] = {};
};

JpegSchermbuffer jpegSchermbuffer;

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

void toonFout(const char* melding) {
  scherm.fillScreen(ST77XX_BLACK);
#if defined(GEBRUIK_GPS)
  scherm.setCursor(10, GpsRegelHoogte + 10);
#else
  scherm.setCursor(10, 10);
#endif
  scherm.setTextColor(ST77XX_WHITE);
  scherm.setTextSize(2);
  scherm.setTextWrap(true);
  scherm.println(melding);
  Serial.println(melding);
#if defined(GEBRUIK_GPS)
  tekenGpsRegel(scherm);
#endif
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

#if defined(GEBRUIK_GPS)
void tekenGpsRegel(Adafruit_GFX& doel) {
  const int links = kaart.pad.isEmpty() ? 0 : schermKaartLinks();
  doel.fillRect(links, 0, doel.width() - links, GpsRegelHoogte, ST77XX_BLACK);
  doel.setCursor(links + 4, 3);
  doel.setTextColor(ST77XX_WHITE);
  doel.setTextSize(1);
  doel.setTextWrap(false);
  doel.print(gpsRegel);
}

bool leesNmeaCoordinaat(const char* tekst, const char* richting, bool isBreedtegraad,
                       double& graden) {
  const char positief = isBreedtegraad ? 'N' : 'E';
  const char negatief = isBreedtegraad ? 'S' : 'W';
  if ((richting[0] != positief && richting[0] != negatief) || richting[1] != '\0') return false;

  char* einde;
  const double waarde = strtod(tekst, &einde);
  if (einde == tekst || *einde != '\0' || !isfinite(waarde) || waarde < 0) return false;

  // NMEA gebruikt graden en decimale minuten, bijvoorbeeld 5206.0000.
  const double heleGraden = floor(waarde / 100);
  const double minuten = waarde - heleGraden * 100;
  const double decimaal = heleGraden + minuten / 60;
  if (minuten >= 60 || decimaal > (isBreedtegraad ? 90 : 180)) return false;

  graden = richting[0] == negatief ? -decimaal : decimaal;
  return true;
}

bool leesGga(char* zin, char* regel) {
  // Accepteer zowel $GPGGA als $GNGGA en controleer de checksum.
  if (zin[0] != '$' || strlen(zin) < 10 || strncmp(zin + 3, "GGA,", 4) != 0) return false;
  char* ster = strchr(zin, '*');
  if (!ster || strlen(ster + 1) != 2 ||
      !isxdigit(static_cast<unsigned char>(ster[1])) ||
      !isxdigit(static_cast<unsigned char>(ster[2]))) return false;
  uint8_t checksum = 0;
  for (const char* teken = zin + 1; teken < ster; ++teken) {
    checksum ^= uint8_t(*teken);
  }
  if (checksum != strtoul(ster + 1, nullptr, 16)) return false;
  *ster = '\0';

  char* velden[6];  // UTC, breedtegraad, N/S, lengtegraad, E/W, fixkwaliteit.
  char* volgende = zin + 7;
  for (char*& veld : velden) {
    veld = volgende;
    char* komma = strchr(volgende, ',');
    if (!komma) return false;
    *komma = '\0';
    volgende = komma + 1;
  }

  const char* kwaliteit = velden[5];
  double breedtegraad;
  double lengtegraad;
  if (kwaliteit[0] >= '1' && kwaliteit[0] <= '5' && kwaliteit[1] == '\0' &&
      leesNmeaCoordinaat(velden[1], velden[2], true, breedtegraad) &&
      leesNmeaCoordinaat(velden[3], velden[4], false, lengtegraad)) {
    snprintf(regel, GpsRegelLengte, "GPS: %.6f, %.6f", breedtegraad, lengtegraad);
  } else {
    strcpy(regel, "GPS: wacht op fix");
  }
  return true;
}

void werkGpsRegelBij() {
  static char zin[96];
  static size_t lengte = 0;
  static unsigned long laatsteGga = 0;
  char regel[GpsRegelLengte];
  bool ontvangen = false;
  while (gpsPoort.available()) {
    const char teken = char(gpsPoort.read());
    if (teken == '$') {
      zin[0] = teken;
      lengte = 1;
    } else if (teken == '\n') {
      zin[lengte] = '\0';
      if (lengte && leesGga(zin, regel)) {
        laatsteGga = millis();
        ontvangen = true;
      }
      lengte = 0;
    } else if (lengte && teken != '\r') {
      if (lengte < sizeof(zin) - 1) {
        zin[lengte++] = teken;
      } else {
        lengte = 0;
      }
    }
  }

  if (!ontvangen) {
    if (millis() - laatsteGga < GpsTimeoutMs) return;
    strcpy(regel, "GPS: wacht op data");
  }
  if (strcmp(regel, gpsRegel) != 0) {
    strcpy(gpsRegel, regel);
    tekenGpsRegel(scherm);
  }
}
#endif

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
  const bool gebufferd = jpegSchermbuffer.actief();
  const bool zelfdeSchaal = bronBreedte == weergave.breedte && bronHoogte == weergave.hoogte;
  if (!gebufferd && zelfdeSchaal) {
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

  if (zelfdeSchaal) {
    for (int schermY = boven; schermY < onder; ++schermY) {
      const uint16_t* bron = pixels + (schermY - blokBoven) * breedte + (links - blokLinks);
      memcpy(jpegSchermbuffer.rij(schermY) + links, bron, zichtBreedte * sizeof(uint16_t));
    }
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
      uint16_t* doel = gebufferd ? jpegSchermbuffer.rij(startY + rij) + links
                                 : geschaaldeRijen + rij * zichtBreedte;
      for (int kolom = 0; kolom < zichtBreedte; ++kolom) {
        const int bronX = (links + kolom - weergave.x) * bronBreedte / weergave.breedte - x;
        doel[kolom] = pixels[bronY * breedte + bronX];
      }
    }
    if (!gebufferd) scherm.drawRGBBitmap(links, startY, geschaaldeRijen, zichtBreedte, rijen);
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

void tekenRdAs(Adafruit_GFX& doel, bool kolommen, float begin, float einde, float afstand,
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
        doel.drawFastVLine(lijn, lijnBegin, lijnEinde - lijnBegin, RasterKleur);
      } else {
        doel.drawFastHLine(-lijn, lijnBegin, lijnEinde - lijnBegin, RasterKleur);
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
      doel.setCursor(labelBegin, schermKaartOnder() + (LabelHoogte - 8) / 2);
    } else {
      doel.setCursor((LabelBreedte - tekstBreedte) / 2, -centrum - 4);
    }
    doel.print(tekst);
  }
}

void tekenRdRaster(Adafruit_GFX& doel) {
  const RasterGegevens& raster = kaart.raster;
  const float schaalX = float(weergave.breedte) / kaart.breedte;
  const float schaalY = float(weergave.hoogte) / kaart.hoogte;
  const float links = weergave.x + raster.links * schaalX;
  const float boven = weergave.y + raster.boven * schaalY;
  const float rechts = links + raster.breedte * schaalX;
  const float onder = boven + raster.hoogte * schaalY;
  const float afstandX = (rechts - links) * (RdVakMeter * 1000.0f / raster.breedteMm);
  const float afstandY = (onder - boven) * (RdVakMeter * 1000.0f / raster.hoogteMm);

  doel.fillRect(0, 0, LabelBreedte, doel.height(), LabelAchtergrond);
  doel.fillRect(LabelBreedte, schermKaartOnder(), doel.width() - LabelBreedte,
                  LabelHoogte, LabelAchtergrond);
  doel.setTextSize(1);
  doel.setTextColor(ST77XX_WHITE);
  doel.setTextWrap(false);
  tekenRdAs(doel, true, links, rechts, afstandX, schermKaartLinks(), doel.width(),
            max(0, int(ceilf(boven))), min(schermKaartOnder(), int(ceilf(onder))));
  // Voor rijen loopt de as in RD-richting van onder naar boven.
  tekenRdAs(doel, false, -onder, -boven, afstandY, -schermKaartOnder(), 0,
            max(schermKaartLinks(), int(ceilf(links))), min(int(doel.width()), int(ceilf(rechts))));
}

void tekenPijl(Adafruit_GFX& doel) {
  const int middenX = doel.width() / 2;
  const int middenY = doel.height() / 2;
  doel.fillTriangle(middenX, middenY - PijlpuntBovenMidden, middenX - 5, middenY + 5,
                      middenX + 5, middenY + 5, PijlKleur);
  doel.drawTriangle(middenX, middenY - PijlpuntBovenMidden, middenX - 5, middenY + 5,
                      middenX + 5, middenY + 5, ST77XX_BLACK);
}

void tekenKaartlagen(Adafruit_GFX& doel) {
  if (heeftRdKaart()) {
    tekenRdRaster(doel);
  }
  tekenPijl(doel);
#if defined(GEBRUIK_GPS)
  tekenGpsRegel(doel);
#endif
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
  if (resultaat == JDR_OK) return true;

  free(kaartVoorbeeld);
  kaartVoorbeeld = nullptr;
  return false;
}

bool laadKaartVoorbeeld() {
  if (psramFound() && laadKaartInGeheugen(1, kaart.breedte, kaart.hoogte, true)) return true;

  // De JPEG-decoder biedt alleen stappen van 2x. Bewaar zo nodig een tussenmaat.
  const size_t vrijBlok = heap_caps_get_largest_free_block(JpegInternGeheugen);
  if (kaart.basisschaal > 1 && vrijBlok > JpegWerkruimte) {
    const int schaal = kaart.basisschaal / 2;
    const int bronBreedte = kaart.breedte / schaal;
    const int bronHoogte = kaart.hoogte / schaal;
    const size_t budget = vrijBlok - JpegWerkruimte;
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
  tekenKaartlagen(scherm);
}

void tekenZwarteKaartranden(int links, int boven, int rechts, int onder) {
  const int schermBreedte = scherm.width();
  const int schermHoogte = scherm.height();
  if (boven) scherm.fillRect(0, 0, schermBreedte, boven, ST77XX_BLACK);
  if (onder < schermHoogte) scherm.fillRect(0, onder, schermBreedte, schermHoogte - onder, ST77XX_BLACK);
  if (links) scherm.fillRect(0, boven, links, onder - boven, ST77XX_BLACK);
  if (rechts < schermBreedte) scherm.fillRect(rechts, boven, schermBreedte - rechts, onder - boven, ST77XX_BLACK);
}

bool reserveerJpegSchermbuffer() {
  if (scherm.width() != JpegSchermbuffer::Breedte || scherm.height() != JpegSchermbuffer::Hoogte) {
    return false;
  }

  const bool heeftPsram = psramFound();
  if (heeftPsram && jpegSchermbuffer.reserveer(JpegExternGeheugen)) return true;

  const size_t nodig = JpegSchermbuffer::Bytes + JpegWerkruimte;
  const size_t vrij = heap_caps_get_free_size(JpegInternGeheugen);
  if (vrij < nodig) {
    // Het overzicht kan bij uitzoomen opnieuw worden aangemaakt.
    const size_t voorbeeldBytes = size_t(voorbeeldBreedte) * voorbeeldHoogte;
    if (heeftPsram || !kaartVoorbeeld || vrij + voorbeeldBytes < nodig) return false;
    free(kaartVoorbeeld);
    kaartVoorbeeld = nullptr;
    jpegVoorbeeldHerstellen = true;
  }

  return jpegSchermbuffer.reserveer(JpegInternGeheugen);
}

bool tekenJpegKaart() {
  const int gewensteBreedte = min(weergave.breedte, int(kaart.breedte));
  const int gewensteHoogte = min(weergave.hoogte, int(kaart.hoogte));
  if (jpegVoorbeeldHerstellen && gewensteBreedte <= voorbeeldBreedte && gewensteHoogte <= voorbeeldHoogte) {
    jpegVoorbeeldHerstellen = false;
    laadKaartVoorbeeld();
  }
  if (kaartVoorbeeld && gewensteBreedte <= voorbeeldBreedte && gewensteHoogte <= voorbeeldHoogte) {
    tekenKaartVoorbeeld();
    return true;
  }

  const bool gebufferd = reserveerJpegSchermbuffer();
  // Het oude beeld blijft zichtbaar terwijl de JPEG in de schermbuffer wordt opgebouwd.
  TJpgDec.setJpgScale(weergave.jpegSchaal);
  const JRESULT resultaat = TJpgDec.drawFsJpg(0, 0, kaart.pad, LittleFS);
  if (resultaat == JDR_OK || resultaat == JDR_INTR) {
    if (gebufferd) {
      tekenKaartlagen(jpegSchermbuffer);
      jpegSchermbuffer.toon();
      jpegSchermbuffer.geefVrij();
    } else {
      const int schermBreedte = scherm.width();
      const int schermHoogte = scherm.height();
      tekenZwarteKaartranden(
          constrain(weergave.x, 0, schermBreedte),
          constrain(weergave.y, 0, schermHoogte),
          constrain(weergave.x + weergave.breedte, 0, schermBreedte),
          constrain(weergave.y + weergave.hoogte, 0, schermHoogte));
      tekenKaartlagen(scherm);
    }
    return true;
  }
  if (gebufferd) jpegSchermbuffer.geefVrij();
  if (!kaartVoorbeeld) return false;

  Serial.println("JPEG opnieuw lezen mislukt, kaartbuffer gebruikt.");
  tekenKaartVoorbeeld();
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

  tekenZwarteKaartranden(links, boven, rechts, onder);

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
  tekenKaartlagen(scherm);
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
      Serial.printf("Tegelkaart onleesbaar: %s\n", kaartpad.c_str());
    }
  }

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
      foutmelding = "JPG te groot (max. 2560 x 1920)";
      continue;
    }

    kaart = {kaartpad, breedte, hoogte, schaal, leesRasterGegevens(kaartpad, breedte, hoogte)};
    rasterAan = heeftRdKaart();
    weergave = {};
    stelZoomIn(beginZoom);
    jpegVoorbeeldHerstellen = false;
    laadKaartVoorbeeld();
    if (tekenJpegKaart()) return;
  }

  kaart.pad = "";
  toonFout(foutmelding);
}

void setup() {
  Serial.begin(115200);
  SPI.begin(SchermSck, -1, SchermMosi, SchermCs);
  scherm.init(240, 320);
  scherm.setRotation(1);
  laadKaart(initialiseerZoomwiel());
#if defined(GEBRUIK_GPS)
  gpsPoort.setRxBufferSize(1024);
  gpsPoort.begin(9600, SERIAL_8N1, GpsRxPin, GpsTxPin);
#endif
  if (!kaart.pad.isEmpty()) {
    Serial.printf("Kaart: %s\n", kaart.pad.c_str());
    Serial.printf("Zoom 1-%d | WASD bewegen | G raster | P x y (meter)\n", HoogsteZoom);
  }
}

bool plaatsKaartpunt(double meterX, double meterY) {
  if (!heeftRdKaart() || kaart.pad.isEmpty()) {
    Serial.println("Geen kaart met metergrenzen geladen.");
    return false;
  }

  const RasterGegevens& raster = kaart.raster;
  const double breedteMeter = raster.breedteMm / 1000.0;
  const double hoogteMeter = raster.hoogteMm / 1000.0;
  if (meterX < 0 || meterX > breedteMeter || meterY < 0 || meterY > hoogteMeter) {
    Serial.println("Punt ligt buiten de kaart.");
    return false;
  }

  // Het nulpunt ligt linksonder in het kaartvlak. Scherm-Y loopt naar beneden.
  const double bronX = raster.links + meterX / breedteMeter * raster.breedte;
  const double bronY = raster.boven + (1.0 - meterY / hoogteMeter) * raster.hoogte;
  weergave.x = scherm.width() / 2 - lround(bronX * weergave.breedte / kaart.breedte);
  weergave.y = scherm.height() / 2 - PijlpuntBovenMidden -
               lround(bronY * weergave.hoogte / kaart.hoogte);
  return true;
}

bool leesKaartpunt(const char* invoer, double& meterX, double& meterY) {
  char* einde;
  meterX = strtod(invoer, &einde);
  if (einde == invoer || !isfinite(meterX) || !isspace(static_cast<unsigned char>(*einde))) return false;
  const char* beginY = einde;
  meterY = strtod(beginY, &einde);
  if (einde == beginY || !isfinite(meterY)) return false;
  while (isspace(static_cast<unsigned char>(*einde))) ++einde;
  return *einde == '\0';
}

int leesSerieleOpdracht(int& gevraagdeZoom, double& meterX, double& meterY) {
  constexpr unsigned long PauzeNaCijferMs = 50;
  static int zoomInvoer = -1;
  static unsigned long laatsteCijfer = 0;
  static bool puntInvoer = false;
  static bool invoerTeLang = false;
  static char puntRegel[64];
  static size_t lengte = 0;

  if (puntInvoer) {
    while (Serial.available()) {
      const int teken = Serial.read();
      if (teken == '\r' || teken == '\n') {
        puntInvoer = false;
        puntRegel[lengte] = '\0';
        if (!invoerTeLang && leesKaartpunt(puntRegel, meterX, meterY)) return 'p';
        Serial.println("Gebruik P x y, bijvoorbeeld P 125 80.");
        return 0;
      }
      if (lengte < sizeof(puntRegel) - 1) {
        puntRegel[lengte++] = char(teken);
      } else {
        invoerTeLang = true;
      }
    }
    return 0;
  }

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

  const int opdracht = volgend < 0 ? 0 : tolower(Serial.read());
  if (opdracht == 'p') {
    puntInvoer = true;
    invoerTeLang = false;
    lengte = 0;
    return 0;
  }
  return opdracht;
}

void loop() {
#if defined(GEBRUIK_GPS)
  werkGpsRegelBij();
#endif
  const int wielZoom = leesZoomwiel();
  int serieleZoom = 0;
  double meterX = 0;
  double meterY = 0;
  const int opdracht = leesSerieleOpdracht(serieleZoom, meterX, meterY);
  if (opdracht == 'p' && kaart.pad.isEmpty()) {
    Serial.println("Geen kaart met metergrenzen geladen.");
    return;
  }
  if (kaart.pad.isEmpty() || (!opdracht && !serieleZoom && !wielZoom)) {
    return;
  }

  const int oudeZoom = zoomNiveau;
  const int oudeX = weergave.x;
  const int oudeY = weergave.y;
  if (opdracht == 'p') {
    if (!plaatsKaartpunt(meterX, meterY)) return;
  } else if (serieleZoom) {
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
          Serial.println("Deze kaart heeft geen rastergegevens.");
          if (!wielZoom) return;
        }
        break;
      default:
        if (!wielZoom) return;
        break;
    }
  }

  if (opdracht != 'p') begrensKaartpositie();
  if (zoomNiveau != oudeZoom || weergave.x != oudeX || weergave.y != oudeY || (opdracht == 'g' && heeftRdKaart())) {
    if (tegelBestand) {
      tekenTegelkaart();
    } else if (!tekenJpegKaart()) {
      toonFout("JPEG onleesbaar");
      return;
    }
  }
}
