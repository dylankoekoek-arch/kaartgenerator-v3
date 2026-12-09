# Kaartgenerator v3

Open `kaart_generatorv3.html` in je browser en voer GPS-hoekpunten in om een veldkaart te maken. Klik op **Toon kaart** om dezelfde uitsnede te bekijken op de PDOK-zomerfoto, de PDOK-winterfoto en de TOP10NL-straatkaart. Kies per kaart JPEG, PNG of WebP. Beide luchtfoto's zijn ook beschikbaar als BMP en RGB565 (`.bin`, 16 bits per pixel, big-endian). Voor de straatkaart is er ook SVG met bewerkbare kaartvormen uit TOP10NL.

Met **Bestandsresolutie** kies je voor alle rasterdownloads 320 × 240, 640 × 480, 1280 × 960, 2560 × 1920 of 5120 × 3840 pixels. De keuzelijst begint op 320 × 240 pixels. Bij het downloaden vraagt de generator een nieuw beeld van hetzelfde gebied op bij PDOK. Grote kaartbeelden worden in kleinere delen opgehaald en als één bestand opgeslagen. Kies voor de kaartdisplay **JPEG voor ESP32** op 1280 × 960 pixels. Bij grotere RGB565-bestanden staat de resolutie in de bestandsnaam.

## Coördinatenraster

Vink **Coördinatenraster tonen** aan voor vakken van standaard 100 bij 100 meter in **RD New (EPSG:28992)**. De GPS-hoekpunten worden naar RD omgerekend. A1 begint linksonder in de rechthoek rond de gekozen hoekpunten. De kolomletters staan onderaan en lopen naar rechts als A, B, …, Z, AA. De cijfers staan links en lopen vanaf 1 naar boven. Vakken rechts en boven kunnen gedeeltelijk zichtbaar zijn. De lijnen en labels gaan mee in een gewone JPEG. Kies **JPEG voor ESP32** om de RD-afmetingen in hetzelfde JPEG-bestand te bewaren. De ESP32-export rondt de uitsnede naar buiten af op veelvouden van 100 RD-meter en bevat minimaal 3 bij 3 vakken. De rode lijn blijft de gekozen grens. De ESP32 tekent zelf vakken van 100 bij 100 meter en toont aan de schermranden de letters en cijfers van de zichtbare vakken.
