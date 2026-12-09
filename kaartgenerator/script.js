function maakWmsAanvraag({
  dienst,
  laag,
  bbox,
  breedte,
  hoogte,
  formaat,
  projectie,
}) {
  const url = new URL(dienst);
  url.search = new URLSearchParams({
    SERVICE: "WMS",
    VERSION: "1.1.1",
    REQUEST: "GetMap",
    LAYERS: laag,
    STYLES: "",
    FORMAT: formaat,
    SRS: projectie,
    BBOX: bbox.join(","),
    WIDTH: Math.max(1, Math.round(breedte)),
    HEIGHT: Math.max(1, Math.round(hoogte)),
  });
  return url;
}

const pdokLuchtfoto = {
  dienst: "https://service.pdok.nl/hwh/luchtfotorgb/wms/v1_0",
  formaat: "image/jpeg",
};

const pdokStraatkaart = {
  dienst: "https://service.pdok.nl/kadaster/brt-top10nl/wms/v1_0",
  laag: "top10nl",
  formaat: "image/png",
};

const rdCode = "EPSG:28992";
// EPSG:28992 met de EPSG-transformatie Amersfoort naar WGS 84 (4).
const rdDefinitie = "+proj=sterea +lat_0=52.1561605555556 +lon_0=5.38763888888889 " +
  "+k=0.9999079 +x_0=155000 +y_0=463000 +ellps=bessel " +
  "+towgs84=565.4171,50.3319,465.5524,1.9342,-1.6677,9.1019,4.0725 +units=m +no_defs";
const rdProjectie = typeof proj4 === "function" ? proj4("EPSG:4326", rdDefinitie) : null;
const rdFout = "De RD-projectie kon niet worden geladen. Vernieuw de pagina.";
const rasterLabelMaat = 18;
const rasterLabelAchtergrond = "#172a21";

function naarRdPunt([breedtegraad, lengtegraad]) {
  if (!rdProjectie) throw new Error(rdFout);
  return rdProjectie.forward([lengtegraad, breedtegraad]);
}

function naarGpsPunt([x, y]) {
  const [lengtegraad, breedtegraad] = rdProjectie.inverse([x, y]);
  return [breedtegraad, lengtegraad];
}

function maakTekenkaartCrs() {
  // Oorsprong en resolutie van PDOK's RD-tegelmatrix bij zoomniveau 00.
  const oorsprongX = -285401.92;
  const oorsprongY = 903401.92;
  const resolutieNul = 3440.64;
  return L.extend({}, L.CRS.Earth, {
    code: rdCode,
    wrapLng: undefined,
    projection: {
      bounds: L.bounds([oorsprongX, 22598.08], [595401.92, oorsprongY]),
      project: ({ lat, lng }) => L.point(naarRdPunt([lat, lng])),
      unproject: ({ x, y }) => L.latLng(naarGpsPunt([x, y])),
    },
    transformation: L.transformation(1, -oorsprongX, -1, oorsprongY),
    scale: (zoom) => 2 ** zoom / resolutieNul,
    zoom: (schaal) => Math.log2(schaal * resolutieNul),
  });
}

function leesHoekpunt(regel) {
  const delen = regel.split(",");
  if (delen.length !== 2 || delen.some((deel) => deel.trim() === "")) {
    throw new Error(
      "Vul twee getallen in, gescheiden door een komma. Gebruik een punt voor decimalen.",
    );
  }

  const [breedtegraad, lengtegraad] = delen.map(Number);
  if (!Number.isFinite(breedtegraad) || !Number.isFinite(lengtegraad)) {
    throw new Error("Vul geldige getallen in, bijvoorbeeld 51.92, 4.48.");
  }
  if (Math.abs(breedtegraad) > 90 || Math.abs(lengtegraad) > 180) {
    throw new Error(
      "Gebruik een breedtegraad tussen −90 en 90 en een lengtegraad tussen −180 en 180.",
    );
  }

  return [breedtegraad, lengtegraad];
}

function berekenRdVak(rdPunten) {
  let [west, zuid] = rdPunten[0];
  let noord = zuid;
  let oost = west;
  for (const [x, y] of rdPunten) {
    west = Math.min(west, x);
    zuid = Math.min(zuid, y);
    oost = Math.max(oost, x);
    noord = Math.max(noord, y);
  }
  return [west, zuid, oost, noord];
}

function berekenKaartvenster(punten, breedte, hoogte) {
  const rdPunten = punten.map(naarRdPunt);
  const bbox = berekenRdVak(rdPunten);
  const [west, zuid, oost, noord] = bbox;
  const gebiedBreedte = oost - west;
  const gebiedHoogte = noord - zuid;
  const rand = 36;
  // Kies de schaal waarbij het hele gebied op het canvas past.
  const schaal = Math.min(
    (breedte - 2 * rand) / gebiedBreedte,
    (hoogte - 2 * rand) / gebiedHoogte,
  );
  if (!Number.isFinite(schaal)) {
    throw new Error("De hoekpunten liggen te dicht bij elkaar om te tekenen.");
  }

  const links = (breedte - gebiedBreedte * schaal) / 2;
  const boven = (hoogte - gebiedHoogte * schaal) / 2;
  const schermpunten = rdPunten.map(([x, y]) => [
    links + (x - west) * schaal,
    boven + (noord - y) * schaal,
  ]);

  return {
    schermpunten,
    bbox,
    kaartvlak: [links, boven, gebiedBreedte * schaal, gebiedHoogte * schaal],
    metersPerPixel: 1 / schaal,
  };
}

function randenRaken(a, b, c, d) {
  // Als de rechthoeken rond de twee randen los van elkaar liggen,
  // kunnen de randen elkaar niet raken.
  for (const as of [0, 1]) {
    if (
      Math.max(a[as], b[as]) < Math.min(c[as], d[as]) ||
      Math.max(c[as], d[as]) < Math.min(a[as], b[as])
    ) {
      return false;
    }
  }

  // Het teken geeft aan of een punt links of rechts van de lijn ligt.
  function kantVanLijn([x1, y1], [x2, y2], [x, y]) {
    const kruisproduct = (x2 - x1) * (y - y1) - (y2 - y1) * (x - x1);
    return Math.abs(kruisproduct) < 1e-8 ? 0 : Math.sign(kruisproduct);
  }

  return (
    kantVanLijn(a, b, c) * kantVanLijn(a, b, d) <= 0 &&
    kantVanLijn(c, d, a) * kantVanLijn(c, d, b) <= 0
  );
}

function heeftKruisendeRanden(punten) {
  for (let eerste = 0; eerste < punten.length; eerste += 1) {
    const a = punten[eerste];
    const b = punten[(eerste + 1) % punten.length];

    // Aangrenzende randen delen al een hoekpunt, ook de eerste en laatste.
    for (let tweede = eerste + 2; tweede < punten.length; tweede += 1) {
      if (eerste === 0 && tweede === punten.length - 1) {
        continue;
      }

      const c = punten[tweede];
      const d = punten[(tweede + 1) % punten.length];
      if (randenRaken(a, b, c, d)) {
        return true;
      }
    }
  }
  return false;
}

function berekenDubbeleOppervlakte(punten) {
  // De formule van Gauss telt de bijdragen van alle randen op.
  let som = 0;
  for (const [index, [x, y]] of punten.entries()) {
    const [volgendeX, volgendeY] = punten[(index + 1) % punten.length];
    som += x * volgendeY - volgendeX * y;
  }
  return som;
}

function controleerGrens(punten) {
  if (heeftKruisendeRanden(punten)) {
    throw new Error(
      "Twee randen kruisen of raken elkaar. Vul de punten in volgorde langs de rand in.",
    );
  }
  if (Math.abs(berekenDubbeleOppervlakte(punten)) < 1e-8) {
    throw new Error(
      "De hoekpunten sluiten geen gebied in. Kies punten die samen een vlak vormen.",
    );
  }
}

function maakGrenspad(punten) {
  const pad = new Path2D();
  const [eerstePunt, ...overigePunten] = punten;
  pad.moveTo(...eerstePunt);
  for (const [x, y] of overigePunten) {
    pad.lineTo(x, y);
  }
  pad.closePath();
  return pad;
}

function tekenGrens(canvas, punten) {
  const pen = canvas.getContext("2d");
  const pad = maakGrenspad(punten);
  pen.clearRect(0, 0, canvas.width, canvas.height);
  pen.fillStyle = "#c6dbc9";
  pen.fill(pad);
  pen.strokeStyle = "#1c593c";
  pen.lineWidth = 3;
  pen.stroke(pad);

  punten.forEach(([x, y], index) => {
    pen.beginPath();
    pen.arc(x, y, 10, 0, 2 * Math.PI);
    pen.fillStyle = "#1c593c";
    pen.fill();
    pen.fillStyle = "#ffffff";
    pen.font = "bold 12px system-ui";
    pen.textAlign = "center";
    pen.textBaseline = "middle";
    pen.fillText(String(index + 1), x, y);
  });
}

async function haalKaartOp(bron, kaartvenster, signal) {
  const [, , breedte, hoogte] = kaartvenster.kaartvlak;
  const aanvraag = maakWmsAanvraag({
    ...bron,
    bbox: kaartvenster.bbox,
    breedte,
    hoogte,
    projectie: rdCode,
  });
  const antwoord = await fetch(aanvraag, { signal });
  if (
    !antwoord.ok ||
    !antwoord.headers.get("Content-Type")?.startsWith(bron.formaat)
  ) {
    throw new Error("PDOK heeft geen kaartafbeelding teruggestuurd.");
  }
  return createImageBitmap(await antwoord.blob());
}

// Een donkere rand houdt het raster ook op lichte kaarten zichtbaar.
function rasterLijnstijlen({ kleur, dekking }) {
  return [
    { breedte: 2, kleur: "#172a21", dekking: dekking * (0.65 / 0.9) },
    { breedte: 1, kleur, dekking },
  ];
}

function aantalRastervakken(maat, afstand) {
  // Een grens die door afronding net voorbij een hele cel ligt telt niet dubbel.
  return Math.max(1, Math.ceil(maat / afstand - 1e-9));
}

function maakRasterpad(kaartvlak, { afstandX, afstandY }) {
  const [links, boven, breedte, hoogte] = kaartvlak;
  const rechts = links + breedte;
  const onder = boven + hoogte;
  let pad = "";
  for (let i = 1; i < aantalRastervakken(breedte, afstandX); i += 1) {
    pad += `M ${links + i * afstandX} ${boven} V ${onder} `;
  }
  for (let i = 1; i < aantalRastervakken(hoogte, afstandY); i += 1) {
    pad += `M ${links} ${onder - i * afstandY} H ${rechts} `;
  }
  return pad.trim();
}

function rasterKolomnaam(index) {
  let naam = "";
  for (let nummer = index + 1; nummer > 0; nummer = Math.floor((nummer - 1) / 26)) {
    naam = String.fromCharCode(65 + (nummer - 1) % 26) + naam;
  }
  return naam;
}

function maakRasterlabels(kaartvlak, { afstandX, afstandY, labelMaat }) {
  const [links, boven, breedte, hoogte] = kaartvlak;
  const letterMaat = Math.round(labelMaat * 2 / 3);
  const onder = boven + hoogte;
  const banden = [
    [links - labelMaat, onder, breedte + labelMaat, labelMaat],
    [links - labelMaat, boven, labelMaat, hoogte],
  ];
  const labels = [];
  // Laat op dichtgetekende kaarten labels weg zodat de zichtbare labels leesbaar blijven.
  const kolomStap = Math.max(1, Math.ceil(2 * letterMaat / afstandX));
  const rijStap = Math.max(1, Math.ceil(1.2 * letterMaat / afstandY));
  for (let i = 0; i < aantalRastervakken(breedte, afstandX); i += kolomStap) {
    const start = i * afstandX;
    const midden = (start + Math.min(breedte, start + afstandX)) / 2;
    labels.push([links + midden, onder + labelMaat / 2, rasterKolomnaam(i)]);
  }
  for (let i = 0; i < aantalRastervakken(hoogte, afstandY); i += rijStap) {
    const start = i * afstandY;
    const midden = (start + Math.min(hoogte, start + afstandY)) / 2;
    labels.push([links - labelMaat / 2, onder - midden, String(i + 1)]);
  }
  return { banden, labels, letterMaat };
}

function tekenRaster(pen, kaartvlak, raster) {
  if (!raster.afstandX) return;
  const pad = new Path2D(maakRasterpad(kaartvlak, raster));
  pen.save();
  for (const { breedte, kleur, dekking } of rasterLijnstijlen(raster)) {
    pen.lineWidth = breedte;
    pen.strokeStyle = kleur;
    pen.globalAlpha = dekking;
    pen.stroke(pad);
  }
  pen.restore();
}

function tekenRasterlabels(pen, kaartvlak, raster) {
  if (!raster.afstandX) return;
  const { banden, labels, letterMaat } = maakRasterlabels(kaartvlak, raster);
  pen.save();
  pen.fillStyle = rasterLabelAchtergrond;
  for (const band of banden) pen.fillRect(...band);
  pen.fillStyle = "#ffffff";
  pen.font = `600 ${letterMaat}px system-ui`;
  pen.textAlign = "center";
  pen.textBaseline = "middle";
  for (const [x, y, tekst] of labels) pen.fillText(tekst, x, y);
  pen.restore();
}

function tekenRodeGrens(pen, pad) {
  pen.strokeStyle = "#ff3333";
  pen.lineWidth = 1.5;
  pen.stroke(pad);
}

function maakKaartUitsnede(kaartvenster, afbeelding, raster) {
  const [x, y, breedte, hoogte] = kaartvenster.kaartvlak;
  const links = Math.floor(x) - 1;
  const boven = Math.floor(y) - 1;
  const uitsnede = document.createElement("canvas");
  uitsnede.width = Math.ceil(x + breedte) - links + 1;
  uitsnede.height = Math.ceil(y + hoogte) - boven + 1;

  const pen = uitsnede.getContext("2d");
  // Verschuif het pad van het grote canvas naar de kleinere uitsnede.
  pen.translate(-links, -boven);
  const pad = maakGrenspad(kaartvenster.schermpunten);
  pen.save();
  pen.clip(pad);
  pen.drawImage(afbeelding, ...kaartvenster.kaartvlak);
  tekenRaster(pen, kaartvenster.kaartvlak, raster);
  pen.restore();
  tekenRodeGrens(pen, pad);
  return { uitsnede, links, boven };
}

function tekenKaart(canvas, kaartvenster, afbeelding, raster) {
  const { uitsnede, links, boven } = maakKaartUitsnede(
    kaartvenster,
    afbeelding,
    raster,
  );
  const voorvertoning = canvas.getContext("2d");
  voorvertoning.fillStyle = "#000000";
  voorvertoning.fillRect(0, 0, canvas.width, canvas.height);
  voorvertoning.drawImage(uitsnede, links, boven);
  tekenRasterlabels(voorvertoning, kaartvenster.kaartvlak, raster);
  return uitsnede;
}

function maakDownloadCanvas(formaat, resolutie) {
  const afbeelding = document.createElement("canvas");
  afbeelding.width = resolutie.breedte;
  afbeelding.height = resolutie.hoogte;
  const pen = afbeelding.getContext("2d");

  // Deze formaten ondersteunen geen transparantie buiten de veldgrens.
  if (formaat === "jpeg" || formaat === "bin" || formaat === "bmp") {
    pen.fillStyle = "#000000";
    pen.fillRect(0, 0, afbeelding.width, afbeelding.height);
  }
  return afbeelding;
}

function tekenBronvermelding(pen, breedte, bronvermelding) {
  pen.save();
  pen.font = "10px system-ui";
  pen.textAlign = "right";
  pen.textBaseline = "top";
  pen.lineWidth = 2.5;
  pen.lineJoin = "round";
  pen.strokeStyle = "#172a21";
  pen.fillStyle = "#ffffff";
  pen.strokeText(bronvermelding, breedte - 5, 5, breedte - 10);
  pen.fillText(bronvermelding, breedte - 5, 5, breedte - 10);
  pen.restore();
}

function berekenEsp32Kaartvenster(kaartvenster) {
  const vakMeter = 100;
  const minimumVakken = 3;
  const [west, zuid, oost, noord] = kaartvenster.bbox;
  const eersteKolom = Math.floor(west / vakMeter);
  const eersteRij = Math.floor(zuid / vakMeter);
  const kolommen = Math.ceil(oost / vakMeter) - eersteKolom;
  const rijen = Math.ceil(noord / vakMeter) - eersteRij;
  const nieuwWest = (eersteKolom - Math.floor(Math.max(0, minimumVakken - kolommen) / 2)) * vakMeter;
  const nieuwZuid = (eersteRij - Math.floor(Math.max(0, minimumVakken - rijen) / 2)) * vakMeter;
  const breedte = Math.max(minimumVakken, kolommen) * vakMeter;
  const hoogte = Math.max(minimumVakken, rijen) * vakMeter;
  const nieuwNoord = nieuwZuid + hoogte;
  const [links, boven] = kaartvenster.kaartvlak;
  const { metersPerPixel, schermpunten } = kaartvenster;

  // Eén referentiepixel per RD-meter. De export schaalt dit kader naar de JPEG.
  return {
    bbox: [nieuwWest, nieuwZuid, nieuwWest + breedte, nieuwNoord],
    kaartvlak: [0, 0, breedte, hoogte],
    schermpunten: schermpunten.map(([x, y]) => [
      west - nieuwWest + (x - links) * metersPerPixel,
      nieuwNoord - noord + (y - boven) * metersPerPixel,
    ]),
  };
}

function berekenDownloadvenster(kaartvenster, resolutie, labelMaat) {
  const [links, boven, breedte, hoogte] = kaartvenster.kaartvlak;
  const kaartbreedte = resolutie.breedte - labelMaat;
  const kaarthoogte = resolutie.hoogte - labelMaat;
  // Reserveer pixels voor de rode omtrek en rasterlabels.
  const schaal = Math.min(
    (kaartbreedte - 4) / breedte,
    (kaarthoogte - 4) / hoogte,
  );
  const pixelbreedte = Math.max(1, Math.round(breedte * schaal));
  const pixelhoogte = Math.max(1, Math.round(hoogte * schaal));
  const x = labelMaat + Math.floor((kaartbreedte - pixelbreedte) / 2);
  const y = Math.floor((kaarthoogte - pixelhoogte) / 2);
  return {
    bbox: kaartvenster.bbox,
    kaartvlak: [x, y, pixelbreedte, pixelhoogte],
    schermpunten: kaartvenster.schermpunten.map(([puntX, puntY]) => [
      x + (puntX - links) * pixelbreedte / breedte,
      y + (puntY - boven) * pixelhoogte / hoogte,
    ]),
  };
}

async function tekenKaarttegels(pen, bron, venster, signal) {
  const [links, boven, breedte, hoogte] = venster.kaartvlak;
  const [west, zuid, oost, noord] = venster.bbox;
  const metersPerPixelX = (oost - west) / breedte;
  const metersPerPixelY = (noord - zuid) / hoogte;
  // Blijf onder de gepubliceerde PDOK-limiet van 2500 pixels, inclusief overlap.
  const overlap = 2;
  const maximaleTegelmaat = 2500 - 2 * overlap;
  const tegelbreedte = Math.ceil(breedte / Math.ceil(breedte / maximaleTegelmaat));
  const tegelhoogte = Math.ceil(hoogte / Math.ceil(hoogte / maximaleTegelmaat));

  for (let y = 0; y < hoogte; y += tegelhoogte) {
    const onder = Math.min(y + tegelhoogte, hoogte);
    const bronBoven = Math.max(0, y - overlap);
    const bronOnder = Math.min(hoogte, onder + overlap);
    for (let x = 0; x < breedte; x += tegelbreedte) {
      signal.throwIfAborted();
      const rechts = Math.min(x + tegelbreedte, breedte);
      const bronLinks = Math.max(0, x - overlap);
      const bronRechts = Math.min(breedte, rechts + overlap);
      const tegel = await haalKaartOp(bron, {
        bbox: [
          bronLinks === 0 ? west : west + bronLinks * metersPerPixelX,
          bronOnder === hoogte ? zuid : noord - bronOnder * metersPerPixelY,
          bronRechts === breedte ? oost : west + bronRechts * metersPerPixelX,
          bronBoven === 0 ? noord : noord - bronBoven * metersPerPixelY,
        ],
        kaartvlak: [0, 0, bronRechts - bronLinks, bronOnder - bronBoven],
      }, signal);
      try {
        signal.throwIfAborted();
        const deelBreedte = rechts - x;
        const deelHoogte = onder - y;
        pen.drawImage(
          tegel,
          x - bronLinks, y - bronBoven, deelBreedte, deelHoogte,
          links + x, boven + y, deelBreedte, deelHoogte,
        );
      } finally {
        tegel.close();
      }
    }
  }
}

function startDownload(bestand, naam) {
  const adres = URL.createObjectURL(bestand);
  const link = document.createElement("a");
  link.hidden = true;
  link.href = adres;
  link.download = naam;
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(adres), 1000);
}

async function downloadKaart(kaart) {
  const keuze = kaart.formaat.value;
  if (keuze === "svg") return downloadStraatkaartSvg(kaart);
  const voorEsp32 = keuze === "esp32-jpeg";
  const formaat = voorEsp32 ? "jpeg" : keuze;

  if (!kaart.uitsnede || kaart.rasterAanvraag) return;

  const maat = kaartresolutie.value;
  const [breedte, hoogte] = maat.split("x").map(Number);
  const resolutie = { breedte, hoogte };
  if (voorEsp32 && (breedte > 2560 || hoogte > 1920)) {
    kaart.status.textContent = "Kies voor de ESP32 een resolutie van maximaal 2560 × 1920 pixels.";
    return;
  }
  const aanvraag = new AbortController();
  kaart.rasterAanvraag = aanvraag;
  werkDownloadknopBij(kaart);
  const { signal } = aanvraag;
  let foutmelding = "De kaart voor deze resolutie kon niet worden opgehaald. Probeer het opnieuw.";

  try {
    kaart.status.textContent = "Kaart voor download ophalen…";
    const kaartvenster = voorEsp32
      ? berekenEsp32Kaartvenster(getoondKaartvenster)
      : getoondKaartvenster;
    const raster = voorEsp32 ? {} : leesRasterinstelling(kaartvenster);
    const labelMaat = raster.afstandX
      ? Math.round(rasterLabelMaat * resolutie.breedte / 320)
      : 0;
    const venster = berekenDownloadvenster(kaartvenster, resolutie, labelMaat);
    if (labelMaat) {
      // De afgeronde pixelbreedte en -hoogte hebben elk hun eigen schaal.
      raster.afstandX *= venster.kaartvlak[2] / kaartvenster.kaartvlak[2];
      raster.afstandY *= venster.kaartvlak[3] / kaartvenster.kaartvlak[3];
      raster.labelMaat = labelMaat;
    }
    const afbeelding = maakDownloadCanvas(formaat, resolutie);
    const pen = afbeelding.getContext("2d");
    const pad = maakGrenspad(venster.schermpunten);
    pen.save();
    if (!voorEsp32) pen.clip(pad);
    await tekenKaarttegels(pen, kaart.bron, venster, signal);
    tekenRaster(pen, venster.kaartvlak, raster);
    pen.restore();
    tekenRodeGrens(pen, pad);
    tekenRasterlabels(pen, venster.kaartvlak, raster);
    tekenBronvermelding(pen, afbeelding.width, kaart.bronvermelding);

    foutmelding = "Dit formaat kon niet worden opgeslagen. Kies een ander bestandsformaat.";
    const bestand = await maakRasterbestand(afbeelding, formaat);
    const exportbestand = voorEsp32 ? await voegRdRasterGegevensToe(bestand, venster) : bestand;
    if (signal.aborted) return;
    const extensie = formaat === "jpeg" ? "jpg" : formaat;
    const naam = maat === "320x240" ? "kaart" : `kaart-${maat}`;
    startDownload(exportbestand, `${naam}.${extensie}`);
    foutmelding = "";
  } catch {
    // De foutmelding hoort bij de stap die nog bezig was.
  } finally {
    if (kaart.rasterAanvraag === aanvraag) {
      kaart.rasterAanvraag = null;
      kaart.status.textContent = foutmelding;
      werkDownloadknopBij(kaart);
    }
  }
}

async function maakRasterbestand(afbeelding, formaat) {
  if (formaat === "bmp") return maakBmpBestand(afbeelding);
  if (formaat === "bin") return maakRgb565Bestand(afbeelding);
  const bestandstype = `image/${formaat}`;
  const bestand = await new Promise((resolve) => afbeelding.toBlob(resolve, bestandstype, 0.92));
  if (bestand?.type !== bestandstype) throw new Error("Onbeschikbaar bestandsformaat");
  return bestand;
}

function annuleerRasterdownload(kaart) {
  if (!kaart.rasterAanvraag) return;
  kaart.rasterAanvraag.abort();
  kaart.rasterAanvraag = null;
  kaart.status.textContent = "";
}

async function downloadStraatkaartSvg(kaart) {
  const kaartvenster = getoondKaartvenster;
  const { signal } = kaartAanvraag;
  const laadtekst = "Vectorkaart ophalen…";
  kaart.svgSignaal = signal;
  kaart.svgStatus.textContent = laadtekst;
  werkDownloadknopBij(kaart);

  try {
    const lagen = await haalVectorlagenOp(kaartvenster, signal);
    if (signal.aborted || kaart.formaat.value !== "svg") return;
    const raster = leesRasterinstelling(kaartvenster);
    if (!raster.fout) {
      const bestand = maakStraatkaartSvg(
        kaartvenster,
        lagen,
        raster,
        kaart.bronvermelding,
      );
      startDownload(bestand, "kaart.svg");
    }
  } catch (fout) {
    if (!signal.aborted && kaart.formaat.value === "svg") {
      kaart.svgStatus.textContent = fout instanceof RangeError
        ? fout.message
        : "De vectorkaart kon niet worden opgehaald. Probeer het opnieuw.";
    }
  } finally {
    if (kaart.svgSignaal === signal) {
      kaart.svgSignaal = null;
      if (kaart.svgStatus.textContent === laadtekst) kaart.svgStatus.textContent = "";
      werkDownloadknopBij(kaart);
    }
  }
}

const formulier = document.querySelector("#hoekpunt-formulier");
const velden = document.querySelector("#hoekpunten");
const sjabloon = document.querySelector("#hoekpunt-sjabloon");
const toevoegknop = document.querySelector("#voeg-hoekpunt-toe");
const verwijderknop = document.querySelector("#verwijder-hoekpunt");
const wisknop = document.querySelector("#wis-hoekpunten");
const rechthoekknop = document.querySelector("#willekeurige-rechthoek");
const pijltjes = document.querySelector("#verplaats-pijltjes");
const resultaat = document.querySelector("#resultaat");
const oppervlakte = document.querySelector("#oppervlakte");
const oppervlakteGetal = new Intl.NumberFormat("nl-NL", { maximumFractionDigits: 0 });
const luchtfotoCanvas = document.querySelector("#grens");
const kaartvergelijking = document.querySelector("#kaartvergelijking");
const kaartresolutie = document.querySelector("#kaartresolutie");
const rasterSchakelaar = document.querySelector("#raster-aan");
const rasterVakgrootte = document.querySelector("#raster-vakgrootte");
const rasterKleur = document.querySelector("#raster-kleur");
const rasterTransparantie = document.querySelector("#raster-transparantie");
const rasterPercentage = document.querySelector("#raster-percentage");
const rasterStatus = document.querySelector("#raster-status");
const luchtfoto = {
  bron: { ...pdokLuchtfoto, laag: "Actueel_ortho25" },
  canvas: luchtfotoCanvas,
  status: document.querySelector("#luchtfoto-status"),
  formaat: document.querySelector("#luchtfoto-formaat"),
  downloadknop: document.querySelector("#download-luchtfoto"),
  bronvermelding: "© Beeldmateriaal Nederland via PDOK (CC BY 4.0)",
  afbeelding: null,
  uitsnede: null,
};
const winterluchtfoto = {
  bron: { ...pdokLuchtfoto, laag: "Actueel_orthoHR" },
  canvas: document.querySelector("#winterluchtfoto"),
  status: document.querySelector("#winterluchtfoto-status"),
  formaat: document.querySelector("#winterluchtfoto-formaat"),
  downloadknop: document.querySelector("#download-winterluchtfoto"),
  bronvermelding: luchtfoto.bronvermelding,
  afbeelding: null,
  uitsnede: null,
};
const straatkaart = {
  bron: pdokStraatkaart,
  canvas: document.querySelector("#straatkaart"),
  status: document.querySelector("#straatkaart-status"),
  formaat: document.querySelector("#straatkaart-formaat"),
  svgStatus: document.querySelector("#straatkaart-export-status"),
  svgSignaal: null,
  downloadknop: document.querySelector("#download-straatkaart"),
  bronvermelding: "© Kadaster TOP10NL via PDOK (CC BY 4.0)",
  afbeelding: null,
  uitsnede: null,
};
const kaarten = [luchtfoto, winterluchtfoto, straatkaart];
let kaartAanvraag;
let getoondKaartvenster;
let tekenkaart;
let hoekpuntlaag;
let tekenraster;

function wisVoorbeeld() {
  // Een antwoord op oude coördinaten mag geen nieuwe uitsnede tonen.
  kaartAanvraag?.abort();
  getoondKaartvenster = null;
  kaartvergelijking.hidden = true;
  resultaat.textContent = "";
  for (const kaart of kaarten) {
    annuleerRasterdownload(kaart);
    kaart.afbeelding?.close();
    kaart.afbeelding = null;
    kaart.uitsnede = null;
    kaart.canvas.hidden = true;
    kaart.downloadknop.disabled = true;
    kaart.svgStatus?.replaceChildren();
    kaart.status.textContent = "";
  }
}

function leesRasterinstelling(kaartvenster) {
  const dekking = (100 - rasterTransparantie.valueAsNumber) / 100;
  if (!rasterSchakelaar.checked || dekking === 0) return {};

  const meters = rasterVakgrootte.valueAsNumber;
  if (!Number.isFinite(meters) || meters <= 0) {
    return { fout: "Vul een vakgrootte groter dan 0 meter in." };
  }
  if (!kaartvenster) return {};

  const afstand = Math.min(meters / kaartvenster.metersPerPixel, Number.MAX_SAFE_INTEGER);
  if (afstand < 3) {
    return {
      fout: "De rasterlijnen liggen te dicht bij elkaar. Kies een groter vak.",
    };
  }
  return {
    afstandX: afstand,
    afstandY: afstand,
    labelMaat: rasterLabelMaat,
    kleur: rasterKleur.value,
    dekking,
  };
}

function leesTekenpunten() {
  if (!hoekpuntlaag) return [];
  return hoekpuntlaag
    .getLayers()
    .filter((laag) => laag instanceof L.Marker)
    .map((markering) => markering.getLatLng());
}

function berekenTekenvenster(punten) {
  if (punten.length < 3) return null;

  try {
    const kaartvenster = berekenKaartvenster(
      punten.map(({ lat, lng }) => [lat, lng]),
      luchtfotoCanvas.width,
      luchtfotoCanvas.height,
    );
    controleerGrens(kaartvenster.schermpunten);
    return kaartvenster;
  } catch {
    // Bij een onvolledige of kruisende vorm is er nog geen uitsnede.
    return null;
  }
}

function tekenRasterSvg(svg, kaartvenster, raster) {
  const grens = kaartvenster.schermpunten.map((punt) => punt.join(",")).join(" ");
  const lijnen = maakRasterSvgPaden(kaartvenster.kaartvlak, raster);

  svg.setAttribute("viewBox", kaartvenster.kaartvlak.join(" "));
  svg.innerHTML = `
    <clipPath id="tekenraster-grens"><polygon points="${grens}" /></clipPath>
    <g clip-path="url(#tekenraster-grens)" fill="none">${lijnen}</g>
    ${maakRasterSvgLabels(kaartvenster.kaartvlak, raster)}
  `;
}

function rdBoundsVoorOverlay([west, zuid, oost, noord]) {
  const nw = L.latLng(naarGpsPunt([west, noord]));
  const no = L.latLng(naarGpsPunt([oost, noord]));
  const zw = L.latLng(naarGpsPunt([west, zuid]));
  const zo = L.latLng(naarGpsPunt([oost, zuid]));
  // Leaflet positioneert de SVG via deze geprojecteerde kaarthoeken.
  return Object.assign(L.latLngBounds([nw, no, zw, zo]), {
    getNorthWest: () => nw,
    getNorthEast: () => no,
    getSouthWest: () => zw,
    getSouthEast: () => zo,
  });
}

function werkTekenrasterBij(punten, kaartvenster, raster) {
  if (!raster.afstandX || punten.length < 3) {
    tekenraster?.remove();
    tekenraster = null;
    return;
  }

  const grenzen = rdBoundsVoorOverlay(kaartvenster.bbox);
  if (!tekenraster) {
    const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
    svg.setAttribute("preserveAspectRatio", "none");
    svg.setAttribute("overflow", "visible");
    svg.setAttribute("aria-hidden", "true");
    tekenraster = L.svgOverlay(svg, grenzen, {
      className: "tekenkaart-raster",
      interactive: false,
      zIndex: 0,
    }).addTo(tekenkaart).bringToBack();
  }

  tekenRasterSvg(tekenraster.getElement(), kaartvenster, raster);
  tekenraster.setBounds(grenzen);
}

function werkDownloadknopBij(kaart, raster = leesRasterinstelling(getoondKaartvenster)) {
  const downloadKlaar = kaart.formaat.value === "svg"
    ? getoondKaartvenster && kaart.svgSignaal !== kaartAanvraag.signal
    : kaart.uitsnede;
  const rasterFout = kaart.formaat.value !== "esp32-jpeg" && raster.fout;
  kaart.downloadknop.disabled = Boolean(rasterFout || kaart.rasterAanvraag || !downloadKlaar);
}

function werkKaartbeeldBij(kaart, kaartvenster, afbeelding, raster) {
  const uitsnede = tekenKaart(
    kaart.canvas,
    kaartvenster,
    afbeelding,
    raster,
  );
  kaart.uitsnede = uitsnede;
  werkDownloadknopBij(kaart, raster);
}

function werkRasterBij() {
  rasterVakgrootte.disabled = !rasterSchakelaar.checked;
  rasterKleur.disabled = !rasterSchakelaar.checked;
  rasterTransparantie.disabled = !rasterSchakelaar.checked;
  const percentage = `${rasterTransparantie.value}%`;
  rasterPercentage.value = percentage;
  rasterTransparantie.setAttribute("aria-valuetext", percentage);
  const punten = rasterSchakelaar.checked ? leesTekenpunten() : [];
  const kaartvenster = getoondKaartvenster ?? berekenTekenvenster(punten);
  const raster = leesRasterinstelling(kaartvenster);
  rasterStatus.textContent = raster.fout ?? "";
  rasterStatus.hidden = !raster.fout;
  rasterVakgrootte.setAttribute("aria-invalid", String(Boolean(raster.fout)));
  werkTekenrasterBij(punten, kaartvenster, raster);

  for (const kaart of kaarten) {
    annuleerRasterdownload(kaart);
    if (kaart.afbeelding) {
      werkKaartbeeldBij(kaart, kaartvenster, kaart.afbeelding, raster);
    } else {
      werkDownloadknopBij(kaart, raster);
    }
  }
}

function maakHoekpuntMarkering(invoer, nummer) {
  let punt;
  try {
    punt = leesHoekpunt(invoer.value);
  } catch {
    // Tijdens het typen kan een coördinaat nog onvolledig zijn.
    return null;
  }

  return L.marker(punt, {
    draggable: true,
    keyboard: false,
    icon: L.divIcon({
      className: "kaart-hoekpunt",
      html: String(nummer),
      iconSize: [24, 24],
    }),
  }).addTo(hoekpuntlaag);
}

function tekenVeldvorm(punten) {
  const stijl = { color: "#1c593c", weight: 3, interactive: false };
  if (punten.length >= 3) {
    return L.polygon(punten, { ...stijl, fillOpacity: 0.18 }).addTo(hoekpuntlaag);
  }
  if (punten.length === 2) {
    return L.polyline(punten, stijl).addTo(hoekpuntlaag);
  }
}

function tekenHoekpuntenOpKaart(invoervelden, pasKaartAan) {
  if (!hoekpuntlaag) return;

  hoekpuntlaag.clearLayers();
  const markeringen = invoervelden
    .map((invoer, index) => ({
      invoer,
      markering: maakHoekpuntMarkering(invoer, index + 1),
    }))
    .filter(({ markering }) => markering !== null);
  const leesKaartpunten = () =>
    markeringen.map(({ markering }) => markering.getLatLng());
  const punten = leesKaartpunten();
  const vorm = tekenVeldvorm(punten);

  for (const { markering, invoer } of markeringen) {
    markering.on({
      click: L.DomEvent.stopPropagation,
      dragstart: wisVoorbeeld,
      drag: () => {
        // Werk de vorm bij zonder de markering tijdens het slepen te vervangen.
        invoer.value = formateerKaartpunt(markering.getLatLng());
        vorm?.setLatLngs(leesKaartpunten());
        werkOppervlakteBij(invoervelden);
        if (rasterSchakelaar.checked) werkRasterBij();
      },
    });
  }

  if (pasKaartAan) {
    zoomNaarHoekpunten();
  }
}

function zoomNaarHoekpunten(alleenBuitenBeeld = false) {
  const grens = hoekpuntlaag.getBounds();
  if (!grens.isValid()) return;
  if (alleenBuitenBeeld && tekenkaart.getBounds().pad(-0.08).contains(grens)) {
    return;
  }
  tekenkaart.fitBounds(grens, { padding: [32, 32], maxZoom: 18, animate: false });
}

function haalHoekpuntveldenOp() {
  return Array.from(velden.querySelectorAll("input"));
}

function werkHoekpuntenBij(pasKaartAan = false) {
  const invoervelden = haalHoekpuntveldenOp();
  verwijderknop.disabled =
    invoervelden.length === 3 && invoervelden.every((veld) => !veld.value.trim());
  wisVoorbeeld();
  tekenHoekpuntenOpKaart(invoervelden, pasKaartAan);
  werkOppervlakteBij(invoervelden);
  werkRasterBij();
}

function formateerKaartpunt({ lat, lng }) {
  return `${lat.toFixed(6)}, ${lng.toFixed(6)}`;
}

function plaatsHoekpunt({ latlng }) {
  const waarde = formateerKaartpunt(latlng);
  const invoervelden = haalHoekpuntveldenOp();
  if (invoervelden.some((veld) => veld.value === waarde)) return;

  const leegVeld = invoervelden.find((veld) => !veld.value.trim());
  if (leegVeld) {
    leegVeld.value = waarde;
  } else {
    velden.append(maakHoekpuntRij(invoervelden.length + 1, waarde));
  }
  werkHoekpuntenBij();
}

function startTekenkaart() {
  const kaartvak = document.querySelector("#tekenkaart");
  const status = document.querySelector("#tekenkaart-status");
  if (!window.L || !rdProjectie) {
    status.textContent = rdProjectie
      ? "De tekenkaart is niet beschikbaar. Vul de coördinaten handmatig in."
      : rdFout;
    status.hidden = false;
    werkOppervlakteBij(haalHoekpuntveldenOp());
    return;
  }

  kaartvak.hidden = false;
  tekenkaart = L.map(kaartvak, {
    crs: maakTekenkaartCrs(),
    doubleClickZoom: false,
    scrollWheelZoom: false,
  }).setView([52.15, 5.3], 3);
  hoekpuntlaag = L.featureGroup().addTo(tekenkaart);
  tekenkaart.on("click", plaatsHoekpunt);
  tekenkaart.on("resize", ({ oldSize, newSize }) => {
    if (newSize.x < oldSize.x || newSize.y < oldSize.y) {
      zoomNaarHoekpunten(true);
    }
  });
  werkHoekpuntenBij(true);
  voegAchtergrondkaartToe(status);
}

function voegAchtergrondkaartToe(status) {
  const achtergrond = L.tileLayer(
    `https://service.pdok.nl/kadaster/brt-achtergrondkaart/wmts/v2_0/standaard/${rdCode}/{niveau}/{x}/{y}.png`,
    {
      // PDOK schrijft lage zoomniveaus met twee cijfers, bijvoorbeeld 08.
      niveau: ({ z }) => String(z).padStart(2, "0"),
      minZoom: 2,
      maxNativeZoom: 14,
      maxZoom: 20,
      noWrap: true,
      attribution:
        '© <a href="https://www.pdok.nl/introductie/-/article/basisregistratie-topografie-achtergrondkaarten-brt-a-">Kadaster via PDOK</a>',
    },
  );
  achtergrond.on("loading", () => {
    status.hidden = true;
  });
  achtergrond.on("tileerror", () => {
    status.textContent = "Een deel van de achtergrondkaart kon niet worden geladen.";
    status.hidden = false;
  });
  achtergrond.addTo(tekenkaart);
}

async function toonKaart(kaart, kaartvenster, signal) {
  tekenGrens(kaart.canvas, kaartvenster.schermpunten);
  kaart.canvas.hidden = false;
  kaart.status.textContent = "Kaart ophalen…";
  let afbeelding;

  try {
    afbeelding = await haalKaartOp(kaart.bron, kaartvenster, signal);
    if (signal.aborted) return;
    const raster = leesRasterinstelling(kaartvenster);
    werkKaartbeeldBij(kaart, kaartvenster, afbeelding, raster);
    // Bewaar het bronbeeld zodat een rasterwijziging geen nieuw verzoek doet.
    kaart.afbeelding = afbeelding;
    kaart.status.textContent = "";
  } catch {
    if (!signal.aborted) {
      kaart.status.textContent = "Deze kaart kon niet worden geladen.";
    }
  } finally {
    if (afbeelding !== kaart.afbeelding) afbeelding?.close();
  }
}

function maakHoekpuntRij(nummer, waarde = "") {
  const rij = sjabloon.content.firstElementChild.cloneNode(true);
  const invoer = rij.querySelector("input");
  invoer.id = `hoekpunt-${nummer}`;
  invoer.value = waarde;

  const label = rij.querySelector("label");
  label.htmlFor = invoer.id;
  label.textContent = `Hoekpunt ${nummer}`;
  return rij;
}

function voegHoekpuntToe() {
  const nummer = velden.childElementCount + 1;
  const rij = maakHoekpuntRij(nummer);
  velden.append(rij);
  werkHoekpuntenBij();
  rij.querySelector("input").focus();
}

function leesHoekpunten(invoervelden) {
  return invoervelden.map((veld, index) => {
    try {
      return leesHoekpunt(veld.value);
    } catch (fout) {
      throw new Error(`Hoekpunt ${index + 1}. ${fout.message}`);
    }
  });
}

function leesUniekeHoekpunten(invoervelden) {
  const punten = leesHoekpunten(invoervelden);
  const uniekePunten = new Set(punten.map((punt) => punt.join(",")));
  if (uniekePunten.size !== punten.length) {
    throw new Error(
      "Gebruik elk hoekpunt één keer. De laatste rand sluit automatisch aan op het eerste punt.",
    );
  }
  return punten;
}

function leesKaartvenster(invoervelden) {
  const kaartvenster = berekenKaartvenster(
    leesUniekeHoekpunten(invoervelden),
    luchtfotoCanvas.width,
    luchtfotoCanvas.height,
  );
  controleerGrens(kaartvenster.schermpunten);
  return kaartvenster;
}

function werkOppervlakteBij(invoervelden) {
  try {
    const { schermpunten, metersPerPixel } = leesKaartvenster(invoervelden);
    const vierkantePixels = Math.abs(berekenDubbeleOppervlakte(schermpunten)) / 2;
    const vierkanteMeters = vierkantePixels * metersPerPixel ** 2;
    oppervlakte.value = vierkanteMeters < 1
      ? "< 1 m²"
      : `${oppervlakteGetal.format(vierkanteMeters)} m²`;
  } catch {
    oppervlakte.value = "—";
  }
}

function vulWillekeurigeRechthoekIn() {
  // Kleine gebieden rond deze stadscentra blijven binnen Nederland.
  const stadscentra = [
    [52.09, 5.12], // Utrecht
    [53.22, 6.57], // Groningen
    [51.44, 5.48], // Eindhoven
    [51.98, 5.91], // Arnhem
    [52.52, 6.09], // Zwolle
    [51.56, 5.08], // Tilburg
  ];
  const stad = stadscentra[Math.floor(Math.random() * stadscentra.length)];
  const [middenBreedte, middenLengte] = stad.map(
    (graad) => graad + (Math.random() - 0.5) * 0.02,
  );

  const noord = middenBreedte + 0.001;
  const zuid = middenBreedte - 0.001;
  const west = middenLengte - 0.002;
  const oost = middenLengte + 0.002;
  const punten = [
    [noord, west],
    [noord, oost],
    [zuid, oost],
    [zuid, west],
  ];

  const rijen = punten.map(([breedte, lengte], index) =>
    maakHoekpuntRij(index + 1, `${breedte.toFixed(6)}, ${lengte.toFixed(6)}`),
  );
  velden.replaceChildren(...rijen);
  werkHoekpuntenBij(true);
}

function verplaatsHoekpunten(noordMeter, oostMeter) {
  const invoervelden = haalHoekpuntveldenOp();
  const punten = leesHoekpunten(invoervelden);
  const verplaatst = punten.map((punt) => {
    const [x, y] = naarRdPunt(punt);
    return naarGpsPunt([x + oostMeter, y + noordMeter]);
  });
  if (
    verplaatst.some(
      ([breedtegraad, lengtegraad]) =>
        Math.abs(breedtegraad) > 90 || Math.abs(lengtegraad) > 180,
    )
  ) {
    throw new Error(
      "Een of meer hoekpunten vallen na het verplaatsen buiten het geldige bereik.",
    );
  }

  invoervelden.forEach((veld, index) => {
    veld.value = verplaatst[index].join(", ");
  });
  werkHoekpuntenBij();
}

function verwijderLaatsteHoekpunt() {
  if (velden.childElementCount > 3) {
    velden.lastElementChild.remove();
  } else {
    const laatste = haalHoekpuntveldenOp().findLast(
      (veld) => veld.value.trim(),
    );
    if (laatste) laatste.value = "";
  }
  werkHoekpuntenBij();
  if (verwijderknop.disabled) {
    wisknop.focus();
  }
}

function wisHoekpunten() {
  velden.replaceChildren(
    maakHoekpuntRij(1),
    maakHoekpuntRij(2),
    maakHoekpuntRij(3),
  );
  werkHoekpuntenBij();
}

function verwerkVerplaatspijl(event) {
  const knop = event.target.closest("button");
  if (!knop) return;
  const { noord = "0", oost = "0" } = knop.dataset;
  try {
    verplaatsHoekpunten(Number(noord), Number(oost));
  } catch (fout) {
    resultaat.textContent = fout.message;
  }
}

function toonKaartvergelijking(kaartvenster) {
  kaartvergelijking.hidden = false;
  getoondKaartvenster = kaartvenster;
  kaartAanvraag = new AbortController();
  werkRasterBij();
  for (const kaart of kaarten) {
    toonKaart(kaart, kaartvenster, kaartAanvraag.signal);
  }
}

function verwerkFormulier(event) {
  event.preventDefault();
  wisVoorbeeld();
  try {
    toonKaartvergelijking(leesKaartvenster(haalHoekpuntveldenOp()));
  } catch (fout) {
    resultaat.textContent = fout.message;
  }
}

toevoegknop.addEventListener("click", voegHoekpuntToe);
rechthoekknop.addEventListener("click", vulWillekeurigeRechthoekIn);
verwijderknop.addEventListener("click", verwijderLaatsteHoekpunt);
wisknop.addEventListener("click", wisHoekpunten);
pijltjes.addEventListener("click", verwerkVerplaatspijl);
formulier.addEventListener("input", () => werkHoekpuntenBij());
formulier.addEventListener("submit", verwerkFormulier);
rasterSchakelaar.addEventListener("change", werkRasterBij);
rasterVakgrootte.addEventListener("input", werkRasterBij);
rasterKleur.addEventListener("input", werkRasterBij);
rasterTransparantie.addEventListener("input", werkRasterBij);
kaartresolutie.addEventListener("change", () => {
  for (const kaart of kaarten) {
    annuleerRasterdownload(kaart);
    werkDownloadknopBij(kaart);
  }
});
for (const kaart of kaarten) {
  kaart.formaat.addEventListener("change", () => {
    annuleerRasterdownload(kaart);
    if (kaart.formaat.value !== "svg") kaart.svgStatus?.replaceChildren();
    werkDownloadknopBij(kaart);
  });
  kaart.downloadknop.addEventListener("click", () => downloadKaart(kaart));
}

startTekenkaart();
