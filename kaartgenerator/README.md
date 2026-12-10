# Kaartgenerator v3

Open `kaart_generatorv3.html` in je browser en voer GPS-hoekpunten in om een veldkaart te maken. Klik op **Toon kaart** om dezelfde uitsnede te bekijken op de PDOK-zomerfoto, de PDOK-winterfoto en de TOP10NL-straatkaart.

De kaartgenerator volgt de systeeminstelling voor lichte of donkere weergave. Met het zon- of maanicoon wissel je zelf van stand. Naast de geschatte oppervlakte staan de maximale west-oostbreedte en zuid-noordhoogte van de gekozen hoekpunten in kilometers, berekend in RD New.
Kies boven de drie kaarten **JPG (.jpg)** of **Tegelkaart (.rdmap)** en klik bij de gewenste kaart op **Download**. Bij **Automatisch** gebruikt JPG 320 × 240 pixels en de tegelkaart 2560 × 1920 pixels. Je kunt voor beide tot 2560 × 1920 pixels kiezen. De generator haalt het beeld op bij PDOK en past de kwaliteit van de tegelkaart zo nodig aan voor de standaard LittleFS-partitie.

## Coördinatenraster

Vink **Coördinatenraster tonen** aan voor vakken van standaard 100 bij 100 meter in **RD New (EPSG:28992)**. De GPS-hoekpunten worden naar RD omgerekend. A1 begint linksonder in de rechthoek rond de gekozen hoekpunten. De kolomletters staan onderaan en lopen naar rechts als A, B, …, Z, AA. De cijfers staan links en lopen vanaf 1 naar boven. Vakken rechts en boven kunnen gedeeltelijk zichtbaar zijn. **Tegelkaart (.rdmap)** en **JPG (.jpg)** bewaren de RD-afmetingen in het kaartbestand. De export rondt de uitsnede naar buiten af op veelvouden van 100 RD-meter en bevat minimaal 3 bij 3 vakken. De rode lijn blijft de gekozen grens. De ESP32 tekent zelf vakken van 100 bij 100 meter en toont aan de schermranden de letters en cijfers van de zichtbare vakken.
