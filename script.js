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
  laag: "Actueel_ortho25",
  formaat: "image/jpeg",
};

const pdokStraatkaart = {
  dienst: "https://service.pdok.nl/kadaster/brt-top10nl/wms/v1_0",
  laag: "top10nl",
  formaat: "image/png",
};

function naarWereldpunt([breedtegraad, lengtegraad]) {
  // Beide kaarten gebruiken Web Mercator. De hele wereld loopt van 0 tot 1.
  const begrensdeBreedtegraad = Math.min(
    85.05112878,
    Math.max(-85.05112878, breedtegraad),
  );
  const radialen = (begrensdeBreedtegraad * Math.PI) / 180;
  return [
    (lengtegraad + 180) / 360,
    (1 - Math.asinh(Math.tan(radialen)) / Math.PI) / 2,
  ];
}

function wereldvakNaarMeters(west, noord, oost, zuid) {
  const wereldhelft = 20037508.342789244;
  return [
    (2 * west - 1) * wereldhelft,
    (1 - 2 * zuid) * wereldhelft,
    (2 * oost - 1) * wereldhelft,
    (1 - 2 * noord) * wereldhelft,
  ];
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

function berekenKaartvenster(punten, breedte, hoogte) {
  const wereldpunten = punten.map(naarWereldpunt);
  let [west, noord] = wereldpunten[0];
  let zuid = noord;
  let oost = west;
  for (const [x, y] of wereldpunten) {
    noord = Math.min(noord, y);
    zuid = Math.max(zuid, y);
    west = Math.min(west, x);
    oost = Math.max(oost, x);
  }

  const gebiedBreedte = oost - west;
  const gebiedHoogte = zuid - noord;
  const rand = 36;
  const schaal = Math.min(
    (breedte - 2 * rand) / gebiedBreedte,
    (hoogte - 2 * rand) / gebiedHoogte,
  );
  if (!Number.isFinite(schaal)) {
    throw new Error("De hoekpunten liggen te dicht bij elkaar om te tekenen.");
  }

  const links = (breedte - gebiedBreedte * schaal) / 2;
  const boven = (hoogte - gebiedHoogte * schaal) / 2;
  const schermpunten = wereldpunten.map(([x, y]) => [
    links + (x - west) * schaal,
    boven + (y - noord) * schaal,
  ]);

  return {
    schermpunten,
    bbox: wereldvakNaarMeters(west, noord, oost, zuid),
    kaartvlak: [links, boven, gebiedBreedte * schaal, gebiedHoogte * schaal],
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

function controleerGrens(punten) {
  let dubbeleOppervlakte = 0;
  for (let eerste = 0; eerste < punten.length; eerste += 1) {
    const a = punten[eerste];
    const b = punten[(eerste + 1) % punten.length];
    dubbeleOppervlakte += a[0] * b[1] - b[0] * a[1];

    // Buren delen al een hoekpunt. Vergelijk alleen randen verderop.
    for (let tweede = eerste + 2; tweede < punten.length; tweede += 1) {
      if (eerste === 0 && tweede === punten.length - 1) {
        continue;
      }

      const c = punten[tweede];
      const d = punten[(tweede + 1) % punten.length];
      if (randenRaken(a, b, c, d)) {
        throw new Error(
          "Twee randen kruisen of raken elkaar. Vul de punten in volgorde langs de rand in.",
        );
      }
    }
  }

  if (Math.abs(dubbeleOppervlakte) < 1e-8) {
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
    projectie: "EPSG:3857",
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

function tekenKaart(canvas, kaartvenster, afbeelding) {
  const [x, y, breedte, hoogte] = kaartvenster.kaartvlak;
  const links = Math.floor(x) - 1;
  const boven = Math.floor(y) - 1;
  const uitsnede = document.createElement("canvas");
  uitsnede.width = Math.ceil(x + breedte) - links + 1;
  uitsnede.height = Math.ceil(y + hoogte) - boven + 1;

  const pen = uitsnede.getContext("2d");
  pen.translate(-links, -boven);
  const pad = maakGrenspad(kaartvenster.schermpunten);
  pen.save();
  pen.clip(pad);
  pen.drawImage(afbeelding, ...kaartvenster.kaartvlak);
  pen.restore();
  pen.strokeStyle = "#ff3333";
  pen.lineWidth = 1.5;
  pen.stroke(pad);

  const voorvertoning = canvas.getContext("2d");
  voorvertoning.fillStyle = "#000000";
  voorvertoning.fillRect(0, 0, canvas.width, canvas.height);
  voorvertoning.drawImage(uitsnede, links, boven);
  return uitsnede;
}

function downloadKaart(kaart) {
  const { uitsnede } = kaart;
  if (!uitsnede) return;
  const formaat = downloadformaat.value;
  const bestandstype = `image/${formaat}`;
  const afbeelding = document.createElement("canvas");
  afbeelding.width = Math.max(uitsnede.width, 270);
  afbeelding.height = uitsnede.height + 18;
  const pen = afbeelding.getContext("2d");

  if (formaat === "jpeg") {
    pen.fillStyle = "#000000";
    pen.fillRect(0, 0, afbeelding.width, afbeelding.height);
  }
  const links = Math.floor((afbeelding.width - uitsnede.width) / 2);
  pen.drawImage(uitsnede, links, 0);
  pen.fillStyle = "#ffffff";
  pen.fillRect(0, uitsnede.height, afbeelding.width, 18);
  pen.fillStyle = "#172a21";
  pen.font = "10px system-ui";
  pen.fillText(kaart.bronvermelding, 5, afbeelding.height - 5);

  afbeelding.toBlob(
    (bestand) => {
      if (kaart.uitsnede !== uitsnede) return;
      if (bestand?.type !== bestandstype) {
        kaart.status.textContent =
          "Dit formaat kon niet worden opgeslagen. Kies een ander bestandsformaat.";
        return;
      }

      const downloadlink = document.createElement("a");
      downloadlink.hidden = true;
      downloadlink.href = URL.createObjectURL(bestand);
      downloadlink.download = `${kaart.bestandsnaam}.${formaat}`;
      document.body.append(downloadlink);
      downloadlink.click();
      downloadlink.remove();
      setTimeout(() => URL.revokeObjectURL(downloadlink.href), 1000);
      kaart.status.textContent = "";
    },
    bestandstype,
    0.92,
  );
}

const formulier = document.querySelector("#hoekpunt-formulier");
const velden = document.querySelector("#hoekpunten");
const sjabloon = document.querySelector("#hoekpunt-sjabloon");
const toevoegknop = document.querySelector("#voeg-hoekpunt-toe");
const verwijderknop = document.querySelector("#verwijder-hoekpunt");
const rechthoekknop = document.querySelector("#willekeurige-rechthoek");
const pijltjes = document.querySelector("#verplaats-pijltjes");
const resultaat = document.querySelector("#resultaat");
const canvas = document.querySelector("#grens");
const kaartvergelijking = document.querySelector("#kaartvergelijking");
const downloadformaat = document.querySelector("#downloadformaat");
const kaarten = [
  {
    bron: pdokLuchtfoto,
    canvas,
    status: document.querySelector("#luchtfoto-status"),
    downloadknop: document.querySelector("#download-luchtfoto"),
    bestandsnaam: "veldkaart-pdok",
    bronvermelding: "© Beeldmateriaal Nederland via PDOK (CC BY 4.0)",
    uitsnede: null,
  },
  {
    bron: pdokStraatkaart,
    canvas: document.querySelector("#straatkaart"),
    status: document.querySelector("#straatkaart-status"),
    downloadknop: document.querySelector("#download-straatkaart"),
    bestandsnaam: "veldkaart-straatkaart",
    bronvermelding: "© Kadaster TOP10NL via PDOK (CC BY 4.0)",
    uitsnede: null,
  },
];
let kaartAanvraag;

function wisVoorbeeld() {
  kaartAanvraag?.abort();
  kaartvergelijking.hidden = true;
  resultaat.textContent = "";
  for (const kaart of kaarten) {
    kaart.uitsnede = null;
    kaart.canvas.hidden = true;
    kaart.downloadknop.disabled = true;
    kaart.status.textContent = "";
  }
}

async function toonKaart(kaart, kaartvenster, signal) {
  kaart.status.textContent = "Kaart ophalen…";

  try {
    const afbeelding = await haalKaartOp(kaart.bron, kaartvenster, signal);
    try {
      if (signal.aborted) return;
      kaart.uitsnede = tekenKaart(kaart.canvas, kaartvenster, afbeelding);
      kaart.downloadknop.disabled = false;
      kaart.status.textContent = "";
    } finally {
      afbeelding.close();
    }
  } catch {
    if (!signal.aborted) {
      kaart.status.textContent = "Deze kaart kon niet worden geladen.";
    }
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
  verwijderknop.disabled = false;
  wisVoorbeeld();
  rij.querySelector("input").focus();
}

function leesHoekpunten(invoervelden) {
  return Array.from(invoervelden, (veld, index) => {
    try {
      return leesHoekpunt(veld.value);
    } catch (fout) {
      throw new Error(`Hoekpunt ${index + 1}. ${fout.message}`);
    }
  });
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
  verwijderknop.disabled = false;
  wisVoorbeeld();
}

function verplaatsHoekpunten(noordMeter, oostMeter) {
  const invoervelden = velden.querySelectorAll("input");
  const punten = leesHoekpunten(invoervelden);
  const gemiddeldeBreedtegraad =
    punten.reduce((som, [breedtegraad]) => som + breedtegraad, 0) /
    punten.length;
  const meterPerGraad = 111_320;
  const lengteFactor = Math.cos((gemiddeldeBreedtegraad * Math.PI) / 180);
  const verschilBreedtegraad = noordMeter / meterPerGraad;
  const verschilLengtegraad = oostMeter / (meterPerGraad * lengteFactor);
  const verplaatst = punten.map(([breedtegraad, lengtegraad]) => [
    breedtegraad + verschilBreedtegraad,
    lengtegraad + verschilLengtegraad,
  ]);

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
  wisVoorbeeld();
}

toevoegknop.addEventListener("click", voegHoekpuntToe);
for (const kaart of kaarten) {
  kaart.downloadknop.addEventListener("click", () => downloadKaart(kaart));
}
rechthoekknop.addEventListener("click", vulWillekeurigeRechthoekIn);
verwijderknop.addEventListener("click", () => {
  velden.lastElementChild.remove();
  verwijderknop.disabled = velden.childElementCount === 3;
  if (verwijderknop.disabled) {
    toevoegknop.focus();
  }
  wisVoorbeeld();
});
formulier.addEventListener("input", wisVoorbeeld);
pijltjes.addEventListener("click", (event) => {
  const knop = event.target.closest("button");
  if (!knop) return;
  const { noord = "0", oost = "0" } = knop.dataset;
  try {
    verplaatsHoekpunten(Number(noord), Number(oost));
  } catch (fout) {
    resultaat.textContent = fout.message;
  }
});

formulier.addEventListener("submit", (event) => {
  event.preventDefault();
  wisVoorbeeld();
  try {
    const hoekpunten = leesHoekpunten(velden.querySelectorAll("input"));
    const uniekePunten = new Set(hoekpunten.map((punt) => punt.join(",")));
    if (uniekePunten.size !== hoekpunten.length) {
      throw new Error(
        "Gebruik elk hoekpunt één keer. De laatste rand sluit automatisch aan op het eerste punt.",
      );
    }

    const kaartvenster = berekenKaartvenster(
      hoekpunten,
      canvas.width,
      canvas.height,
    );
    controleerGrens(kaartvenster.schermpunten);
    kaartvergelijking.hidden = false;
    kaartAanvraag = new AbortController();
    for (const kaart of kaarten) {
      tekenGrens(kaart.canvas, kaartvenster.schermpunten);
      kaart.canvas.hidden = false;
      toonKaart(kaart, kaartvenster, kaartAanvraag.signal);
    }
  } catch (fout) {
    resultaat.textContent = fout.message;
  }
});
