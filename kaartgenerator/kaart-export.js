function splitsTegelJpeg(bytes) {
  const tabellen = [];
  const beeld = [];
  if (bytes[0] !== 0xff || bytes[1] !== 0xd8) throw new Error("Onleesbare JPEG-tegel.");
  for (let begin = 2; begin + 4 <= bytes.length;) {
    if (bytes[begin] !== 0xff) break;
    const marker = bytes[begin + 1];
    if (marker === 0xda) {
      beeld.push(bytes.subarray(begin));
      return { tabellen, beeld };
    }
    const einde = begin + 2 + (bytes[begin + 2] << 8) + bytes[begin + 3];
    if (einde > bytes.length || einde < begin + 4) break;
    const blok = bytes.subarray(begin, einde);
    if (marker === 0xdb || marker === 0xc4) tabellen.push(blok);
    else if (marker < 0xe0 || marker > 0xef) beeld.push(blok);
    begin = einde;
  }
  throw new Error("Onleesbare JPEG-tegel.");
}

async function maakEsp32Tegelkaart(canvas, { kaartvlak, bbox }, signal) {
  const { width, height } = canvas;
  const [west, zuid, oost, noord] = bbox;
  const afmetingen = [Math.round((oost - west) * 1000), Math.round((noord - zuid) * 1000)];
  if (afmetingen.some((waarde) => !(waarde > 0 && waarde <= 0xffffffff))) {
    throw new RangeError("De RD-afmetingen passen niet in de ESP32-export.");
  }

  const tegelMaat = 64;
  const tegel = document.createElement("canvas");
  const overzicht = document.createElement("canvas");
  const pen = overzicht.getContext("2d", { alpha: false });
  const tegelpen = tegel.getContext("2d", { alpha: false });
  const schalen = [1, 2, 4, 8];
  const rondNaarTegels = (maat, schaal) => Math.ceil(Math.floor(maat / schaal) / tegelMaat);
  const aantal = schalen.reduce((som, schaal) =>
    som + rondNaarTegels(width, schaal) * rondNaarTegels(height, schaal), 0);
  const kopBytes = 28;
  // Houd ruimte over voor LittleFS op de standaardpartitie van de NodeMCU-32S.
  const bestandLimiet = 1_360_000;
  const kop = new Uint8Array(kopBytes + 4 * (aantal + 1));
  kop.set(new TextEncoder().encode("RDTILE1\0"));
  const gegevens = new DataView(kop.buffer);
  gegevens.setUint16(8, width);
  gegevens.setUint16(10, height);
  kaartvlak.forEach((waarde, index) => gegevens.setUint16(12 + index * 2, waarde));
  afmetingen.forEach((waarde, index) => gegevens.setUint32(20 + index * 4, waarde));

  kwaliteitPoging:
  for (const kwaliteit of [0.83, 0.68, 0.53, 0.38, 0.23, 0.12]) {
    const delen = [];
    let offset = kop.byteLength;
    let jpegKop;
    let gedeeldeTabellen;
    for (const schaal of schalen) {
      overzicht.width = Math.floor(width / schaal);
      overzicht.height = Math.floor(height / schaal);
      pen.imageSmoothingQuality = "high";
      pen.drawImage(canvas, 0, 0, overzicht.width, overzicht.height);
      for (let y = 0; y < overzicht.height; y += tegelMaat) {
        for (let x = 0; x < overzicht.width; x += tegelMaat) {
          signal.throwIfAborted();
          tegel.width = Math.min(tegelMaat, overzicht.width - x);
          tegel.height = Math.min(tegelMaat, overzicht.height - y);
          tegelpen.drawImage(overzicht, x, y, tegel.width, tegel.height,
            0, 0, tegel.width, tegel.height);
          const jpeg = await new Promise((resolve) => tegel.toBlob(resolve, "image/jpeg", kwaliteit));
          if (jpeg?.type !== "image/jpeg" || jpeg.size > 8192) {
            throw new Error("Onleesbare JPEG-tegel.");
          }
          const bytes = new Uint8Array(await jpeg.arrayBuffer());
          const { tabellen, beeld } = splitsTegelJpeg(bytes);
          if (!jpegKop) {
            // Bewaar gelijke kwantisatie- en Huffmantabellen één keer per kaart.
            gedeeldeTabellen = tabellen;
            jpegKop = new Blob([Uint8Array.of(0xff, 0xd8), ...tabellen]);
            if (jpegKop.size > 1024) throw new Error("JPEG-tabellen zijn te groot.");
            offset += jpegKop.size;
          }
          const deeltTabellen = tabellen.length === gedeeldeTabellen.length &&
            tabellen.every((blok, i) => blok.length === gedeeldeTabellen[i].length &&
              blok.every((byte, j) => byte === gedeeldeTabellen[i][j]));
          const tegeldata = deeltTabellen ? new Blob(beeld) : jpeg;
          gegevens.setUint32(kopBytes + 4 * delen.length, offset);
          delen.push(tegeldata);
          offset += tegeldata.size;
          if (offset > bestandLimiet) continue kwaliteitPoging;
        }
      }
    }
    if (offset <= bestandLimiet) {
      gegevens.setUint32(kopBytes + 4 * aantal, offset);
      return new Blob([kop, jpegKop, ...delen], { type: "application/octet-stream" });
    }
  }
  throw new RangeError("De tegelkaart past niet in LittleFS.");
}

async function voegRdRasterGegevensToe(jpeg, { kaartvlak, bbox }) {
  const [west, zuid, oost, noord] = bbox;
  const breedteMm = Math.round((oost - west) * 1000);
  const hoogteMm = Math.round((noord - zuid) * 1000);
  if (!(breedteMm > 0 && breedteMm <= 0xffffffff && hoogteMm > 0 && hoogteMm <= 0xffffffff)) {
    throw new RangeError("De RD-afmetingen passen niet in de ESP32-export.");
  }

  // APP15 bevat pixelgrenzen (4 × uint16) en RD-afmetingen in mm (2 × uint32).
  const segment = new Uint8Array(28);
  segment.set([0xff, 0xef, 0, segment.length - 2]);
  segment.set(new TextEncoder().encode("RDGRID1\0"), 4);
  const gegevens = new DataView(segment.buffer);
  kaartvlak.forEach((waarde, index) => gegevens.setUint16(12 + index * 2, waarde));
  gegevens.setUint32(20, breedteMm);
  gegevens.setUint32(24, hoogteMm);
  const kop = new DataView(await jpeg.slice(0, 6).arrayBuffer());
  if (kop.byteLength < 6 || kop.getUint16(0) !== 0xffd8) {
    throw new Error("Onleesbare JPEG-kop.");
  }
  // Houd een eventueel JFIF- of Exif-blok op zijn oorspronkelijke eerste plek.
  const eersteMarker = kop.getUint16(2);
  const positie = eersteMarker === 0xffe0 || eersteMarker === 0xffe1
    ? 4 + kop.getUint16(4)
    : 2;
  if (positie > jpeg.size) throw new Error("Onleesbare JPEG-kop.");
  return new Blob([jpeg.slice(0, positie), segment, jpeg.slice(positie)], { type: "image/jpeg" });
}

function maakRasterSvgPaden(kaartvlak, raster) {
  if (!raster.afstandX) return "";
  const pad = maakRasterpad(kaartvlak, raster);
  return rasterLijnstijlen(raster).map(({ breedte, kleur, dekking }) =>
    `<path d="${pad}" stroke="${kleur}" stroke-opacity="${dekking}" stroke-width="${breedte}"
      vector-effect="non-scaling-stroke"/>`,
  ).join("");
}

function maakRasterSvgLabels(kaartvlak, raster) {
  if (!raster.afstandX) return "";
  const { banden, labels, letterMaat } = maakRasterlabels(kaartvlak, raster);
  const achtergrond = banden.map(([x, y, breedte, hoogte]) =>
    `<rect x="${x}" y="${y}" width="${breedte}" height="${hoogte}"/>`,
  ).join("");
  const teksten = labels.map(([x, y, tekst]) =>
    `<text x="${x}" y="${y}">${tekst}</text>`,
  ).join("");
  return `<g fill="${rasterLabelAchtergrond}">${achtergrond}</g>
    <g fill="#ffffff" font-family="system-ui, sans-serif" font-size="${letterMaat}"
      font-weight="600" text-anchor="middle" dominant-baseline="central">${teksten}</g>`;
}
