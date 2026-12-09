#include <Adafruit_ST7789.h>
#include <LittleFS.h>
#include <SPI.h>
#include <TJpg_Decoder.h>
#include <ctype.h>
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

constexpr int HoogsteZoom = 8;
constexpr int VerplaatsStap = 32;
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

constexpr unsigned long WachttijdScherpeKaart = 250;
uint8_t* kaartVoorbeeld = nullptr;
int voorbeeldBreedte = 0;
int voorbeeldHoogte = 0;
bool scherpTekenenGepland = false;
unsigned long tijdLaatsteBeeld = 0;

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
  if (inhoudEinde - inhoudBegin <= schermEinde - schermBegin) {
    return (schermBegin + schermEinde - inhoudBegin - inhoudEinde) / 2;
  }
  return constrain(positie, schermEinde - inhoudEinde, schermBegin - inhoudBegin);
}

void begrensKaartpositie() {
  int links = 0;
  int boven = 0;
  int rechts = weergave.breedte;
  int onder = weergave.hoogte;
  if (heeftRdKaart() && zoomNiveau > 1) {
    const RasterGegevens& raster = kaart.raster;
    links = raster.links * weergave.breedte / kaart.breedte;
    boven = raster.boven * weergave.hoogte / kaart.hoogte;
    rechts = (raster.links + raster.breedte) * weergave.breedte / kaart.breedte;
    onder = (raster.boven + raster.hoogte) * weergave.hoogte / kaart.hoogte;
  }
  const int zichtLinks = zoomNiveau > 1 ? schermKaartLinks() : 0;
  const int zichtOnder = zoomNiveau > 1 ? schermKaartOnder() : scherm.height();
  weergave.x = begrensPositie(weergave.x, links, rechts, zichtLinks, scherm.width());
  weergave.y = begrensPositie(weergave.y, boven, onder, 0, zichtOnder);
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

  // Een JPEG-blok is maximaal 16 pixels breed. Schaal enkele rijen tegelijk.
  constexpr int RijenPerBlok = 16;
  static uint16_t geschaaldeRijen[16 * HoogsteZoom * RijenPerBlok];
  for (int startY = boven; startY < onder; startY += RijenPerBlok) {
    const int rijen = min(RijenPerBlok, onder - startY);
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
  for (int rij = 0; rij < hoogte; ++rij) {
    uint8_t* doel = kaartVoorbeeld + (y + rij) * voorbeeldBreedte + x;
    for (int kolom = 0; kolom < breedte; ++kolom) {
      const uint16_t kleur = pixels[rij * breedte + kolom];
      // RGB565 naar RGB332. Het bedieningsbeeld gebruikt één byte per pixel.
      doel[kolom] = ((kleur >> 8) & 0xE0) | ((kleur >> 6) & 0x1C) | ((kleur >> 3) & 0x03);
    }
  }
  return true;
}

void laadKaartVoorbeeld() {
  for (int schaal = kaart.basisschaal; schaal <= 8; schaal *= 2) {
    voorbeeldBreedte = kaart.breedte / schaal;
    voorbeeldHoogte = kaart.hoogte / schaal;
    if (voorbeeldBreedte == 0 || voorbeeldHoogte == 0) return;

    kaartVoorbeeld = static_cast<uint8_t*>(malloc(voorbeeldBreedte * voorbeeldHoogte));
    if (!kaartVoorbeeld) continue;

    TJpgDec.setJpgScale(schaal);
    TJpgDec.setCallback(bewaarVoorbeeldBlok);
    const JRESULT resultaat = TJpgDec.drawFsJpg(0, 0, kaart.pad, LittleFS);
    TJpgDec.setCallback(tekenJpegBlok);
    if (resultaat == JDR_OK) return;

    free(kaartVoorbeeld);
    kaartVoorbeeld = nullptr;
    return;
  }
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

  TJpgDec.setCallback(tekenJpegBlok);
  const char* foutmelding = "Geen bruikbare JPEG";
  for (File bestand = hoofdmap.openNextFile(); bestand;
       bestand = hoofdmap.openNextFile()) {
    if (bestand.isDirectory()) {
      continue;
    }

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

    kaart = {kaartpad, breedte, hoogte, schaal, leesRasterGegevens(kaartpad, breedte, hoogte)};
    rasterAan = heeftRdKaart();
    weergave = {};
    stelZoomIn(beginZoom);
    if (tekenKaart(true)) {
      hoofdmap.close();
      laadKaartVoorbeeld();
      return;
    }
  }

  kaart.pad = "";
  toonFout(foutmelding);
}

void setup() {
  Serial.begin(115200);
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

void loop() {
  int wielZoom = 0;
#if defined(CONFIG_IDF_TARGET_ESP32)
  wielZoom = leesZoomwiel();
#endif
  const bool serieleInvoer = Serial.available();
  if (!serieleInvoer && !wielZoom) {
    if (scherpTekenenGepland && millis() - tijdLaatsteBeeld >= WachttijdScherpeKaart) {
      scherpTekenenGepland = false;
      if (!tekenKaart(false)) toonFout("JPEG onleesbaar");
    }
    return;
  }
  const int opdracht = serieleInvoer ? tolower(Serial.read()) : 0;
  if (kaart.pad.isEmpty()) {
    return;
  }

  const int oudeZoom = zoomNiveau;
  const int oudeX = weergave.x;
  const int oudeY = weergave.y;
  if (opdracht >= '1' && opdracht <= '0' + HoogsteZoom) {
    stelZoomIn(opdracht - '0');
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
    const bool wisScherm = zoomNiveau != oudeZoom &&
                           (weergave.breedte < scherm.width() || weergave.hoogte < scherm.height());
    if (kaartVoorbeeld) {
      tekenKaartVoorbeeld();
      tijdLaatsteBeeld = millis();
      scherpTekenenGepland = true;
    } else if (!tekenKaart(wisScherm)) {
      toonFout("JPEG onleesbaar");
      return;
    }
  }

  Serial.printf("Zoom %dx | x=%d y=%d | raster %s\n", zoomNiveau, max(0, -weergave.x),
                max(0, -weergave.y), rasterAan ? "aan" : "uit");
}
