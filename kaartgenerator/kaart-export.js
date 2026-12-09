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

function maakBmpBestand(canvas) {
  const { width, height } = canvas;
  const pixels = canvas.getContext("2d").getImageData(0, 0, width, height).data;
  const rijlengte = Math.ceil((width * 3) / 4) * 4;
  const koplengte = 54;
  const bytes = new Uint8Array(koplengte + rijlengte * height);
  const kop = new DataView(bytes.buffer);

  // BMP bewaart rijen van onder naar boven, met kleuren in BGR-volgorde.
  kop.setUint16(0, 0x4d42, true);
  kop.setUint32(2, bytes.length, true);
  kop.setUint32(10, koplengte, true);
  kop.setUint32(14, 40, true);
  kop.setInt32(18, width, true);
  kop.setInt32(22, height, true);
  kop.setUint16(26, 1, true);
  kop.setUint16(28, 24, true);
  kop.setUint32(34, rijlengte * height, true);

  for (let rij = 0; rij < height; rij++) {
    let bron = (height - 1 - rij) * width * 4;
    let doel = koplengte + rij * rijlengte;
    for (let kolom = 0; kolom < width; kolom++) {
      bytes[doel++] = pixels[bron + 2];
      bytes[doel++] = pixels[bron + 1];
      bytes[doel++] = pixels[bron];
      bron += 4;
    }
  }
  return new Blob([bytes], { type: "image/bmp" });
}

function maakRgb565Bestand(canvas) {
  const { width, height } = canvas;
  const pixels = canvas.getContext("2d").getImageData(0, 0, width, height).data;
  const buffer = new DataView(new ArrayBuffer(width * height * 2));
  for (let bron = 0; bron < pixels.length; bron += 4) {
    const rood = pixels[bron] >> 3;
    const groen = pixels[bron + 1] >> 2;
    const blauw = pixels[bron + 2] >> 3;
    buffer.setUint16(bron / 2, (rood << 11) | (groen << 5) | blauw, false);
  }
  return new Blob([buffer.buffer], { type: "application/octet-stream" });
}

const top10nl = "https://api.pdok.nl/kadaster/brt-top10nl/ogc/v1";
const top10nlRdCrs = "http://www.opengis.net/def/crs/EPSG/0/28992";
const vectorlagen = [
  { collectie: "terrein_vlak", naam: "terrein", vulling: "#f2efe9" },
  { collectie: "waterdeel_vlak", naam: "water", vulling: "#a9d8eb" },
  { collectie: "waterdeel_lijn", naam: "waterlopen", lijn: "#89bfd7" },
  { collectie: "wegdeel_vlak", naam: "wegvlakken", vulling: "#ffedbb" },
  { collectie: "wegdeel_hartlijn", naam: "wegen", lijn: "#e1bc70" },
  { collectie: "spoorbaandeel_lijn", naam: "spoor", lijn: "#656865" },
  { collectie: "gebouw_vlak", naam: "gebouwen", vulling: "#b1a6a0", lijn: "#938880" },
];

async function haalVectorlaagOp(laag, bbox, signal) {
  const url = new URL(`${top10nl}/collections/${laag.collectie}/items`);
  // Vraag coördinaten op in dezelfde projectie als de kaartuitsnede.
  url.search = new URLSearchParams({
    bbox: bbox.join(","),
    "bbox-crs": top10nlRdCrs,
    crs: top10nlRdCrs,
    limit: "1000",
    f: "json",
  });

  const objecten = [];
  let pagina = url;
  for (let aantal = 0; pagina; aantal++) {
    if (aantal >= 10) {
      throw new RangeError("Dit gebied is te groot voor SVG. Kies een kleinere uitsnede.");
    }
    const antwoord = await fetch(pagina, { signal });
    if (!antwoord.ok) throw new Error("PDOK-kaartlaag niet beschikbaar");
    const { features, links } = await antwoord.json();
    objecten.push(...features);
    const volgende = links.find((link) => link.rel === "next")?.href;
    pagina = volgende ? new URL(volgende, pagina) : null;
  }
  return { ...laag, objecten };
}

function haalVectorlagenOp(kaartvenster, signal) {
  return Promise.all(
    vectorlagen.map((laag) => haalVectorlaagOp(laag, kaartvenster.bbox, signal)),
  );
}

function maakSvgProjectie({ bbox, kaartvlak }) {
  const [west, zuid, oost, noord] = bbox;
  const [links, boven, breedte, hoogte] = kaartvlak;
  return ([x, y]) => {
    const schermX = links + ((x - west) / (oost - west)) * breedte;
    const schermY = boven + ((noord - y) / (noord - zuid)) * hoogte;
    return `${schermX.toFixed(2)},${schermY.toFixed(2)}`;
  };
}

function maakSvgGeometrie(geometrie, naarPunt) {
  if (!geometrie) return "";
  const { type, coordinates } = geometrie;
  const lijn = (punten) => `M ${punten.map(naarPunt).join(" L ")}`;
  const vlak = (ringen) => ringen.map((ring) => `${lijn(ring)} Z`).join(" ");

  switch (type) {
    case "LineString":
      return lijn(coordinates);
    case "MultiLineString":
      return coordinates.map(lijn).join(" ");
    case "Polygon":
      return vlak(coordinates);
    case "MultiPolygon":
      return coordinates.map(vlak).join(" ");
    case "GeometryCollection":
      return geometrie.geometries.map((deel) => maakSvgGeometrie(deel, naarPunt)).join(" ");
    default:
      return "";
  }
}

function kiesTerreinkleur(landgebruik) {
  if (landgebruik?.startsWith("bos:")) return "#a8cc94";
  if (landgebruik === "grasland") return "#dbe8c7";
  if (landgebruik === "akkerland" || landgebruik === "boomgaard") return "#e8dcb9";
  return "";
}

function tekenSvgLaag(laag, naarPunt) {
  const paden = laag.objecten.map(({ geometry, properties }) => {
    const pad = maakSvgGeometrie(geometry, naarPunt);
    if (!pad) return "";
    const kleur = laag.naam === "terrein"
      ? kiesTerreinkleur(properties?.typelandgebruik)
      : "";
    return kleur ? `<path d="${pad}" fill="${kleur}"/>` : `<path d="${pad}"/>`;
  });
  return `<g id="${laag.naam}" fill="${laag.vulling ?? "none"}" fill-rule="evenodd"
    stroke="${laag.lijn ?? "none"}" stroke-width="1">${paden.join("")}</g>`;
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

function maakStraatkaartSvg(kaartvenster, lagen, raster, bronvermelding) {
  const { kaartvlak, schermpunten } = kaartvenster;
  const [links, boven, breedte, hoogte] = kaartvlak;
  const labelMaat = raster.labelMaat ?? 0;
  const breedteMetLabels = breedte + labelMaat;
  const uitvoerbreedte = Math.max(270, Math.ceil(breedteMetLabels + 4));
  const uitvoerhoogte = Math.ceil(hoogte + labelMaat + 4);
  const x = links - labelMaat + (breedteMetLabels - uitvoerbreedte) / 2;
  const y = boven - 2;
  const punten = schermpunten.map((punt) => punt.join(",")).join(" ");
  const naarPunt = maakSvgProjectie(kaartvenster);
  const kaartlagen = lagen.map((laag) => tekenSvgLaag(laag, naarPunt)).join("\n");

  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="${uitvoerbreedte}"
      height="${uitvoerhoogte}" viewBox="${x} ${y} ${uitvoerbreedte} ${uitvoerhoogte}">
    <title>Straatkaart</title>
    <desc>Uitgesneden en gestileerde TOP10NL-kaart. Licentie: https://creativecommons.org/licenses/by/4.0/</desc>
    <defs><clipPath id="veldgrens"><polygon points="${punten}"/></clipPath></defs>
    <g clip-path="url(#veldgrens)">
      <rect x="${links}" y="${boven}" width="${breedte}" height="${hoogte}" fill="#f2efe9"/>
      ${kaartlagen}
      <g id="raster" fill="none">${maakRasterSvgPaden(kaartvlak, raster)}</g>
    </g>
    <polygon points="${punten}" fill="none" stroke="#ff3333" stroke-width="1.5"/>
    ${maakRasterSvgLabels(kaartvlak, raster)}
    <a href="${top10nl}?f=html">
      <text x="${x + uitvoerbreedte - 5}" y="${y + 13}" font-size="10" text-anchor="end"
        font-family="system-ui, sans-serif" fill="#ffffff" stroke="#172a21" stroke-width="2.5"
        stroke-linejoin="round" paint-order="stroke">${bronvermelding}</text>
    </a>
  </svg>`;
  return new Blob([svg], { type: "image/svg+xml" });
}
