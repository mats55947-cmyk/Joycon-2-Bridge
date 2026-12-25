# Joy-Con 2 Bridge

Homebrew voor een Switch 1 met Atmosphère: verbindt Joy-Con 2's (Switch 2) via Bluetooth LE en biedt ze
aan het systeem aan als gewone controller.

Ontwikkelaar: Mats.

**Status: een paar Joy-Con 2's werkt op firmware 22.5.0 (Atmosphère 1.12.2), ook in games, met motion controls en met de
overlay.**

| Stap | Wat | Status |
| --- | --- | --- |
| 1 | Verbinden, knoppen en sticks, virtuele controller | verbinden en invoer bevestigd op firmware 22.5.0 |
| 2 | Sysmodule: hetzelfde op de achtergrond, dus ook in games | werkt, ook als paar |
| 3 | Motion controls doorgeven | werkt |
| 4 | Overlay voor Ultrahand/Tesla | werkt |

## Installeren

1. Kopieer `joycon2-bridge.nro` naar `/switch/` op de SD-kaart.
2. Open "Joy-Con 2 Bridge" in het homebrew-menu. De app installeert en start het achtergrondprogramma zelf, en werkt het ook
   bij als er een nieuwere app op de kaart staat.
3. Houd SYNC op de Joy-Con 2 ingedrukt tot de lampjes lopen. Zet een Switch 2 in de buurt uit.
4. Sluit de app met `-` + `+` en start een game.

Heb je Ultrahand of Tesla (de map `/switch/.overlays` bestaat), dan zet de app ook de overlay neer. Die toont wat er verbonden is en
heeft schakelaars voor aan/uit en starten met de Switch.

Werkt alles, zet dan met `-` + `Y` automatisch starten aan.

Verwijderen: stop het in de app en verwijder `/atmosphere/contents/4200000000004A32`, `/switch/.overlays/joycon2-bridge.ovl` en `/switch/joycon2-bridge.nro`.
Start de Switch niet goed op nadat automatisch starten aan staat, verwijder dan die eerste map via een pc.

## Goed om te weten

- Elke Joy-Con 2 verschijnt als losse Joy-Con (L) of (R). Een paar maak je in "Houvast/volgorde wijzigen" met L en R tegelijk.
  In de app kun je met `-` + `A` kiezen voor samen een Pro Controller.
- Twee tegelijk: druk SYNC op allebei, vlak na elkaar. Na de eerste wordt nog 8 seconden naar de tweede gezocht. Is er al een
  verbonden, houd daarop dan eerst SL + SR 3 seconden vast. Zoeken tijdens een verbinding kan niet: dat laat Bluetooth crashen.
- Koppelen kan ook in "Houvast/volgorde wijzigen". Het zoeken wisselt daar af met dat van de Switch zelf.
- HOS wist SL en SR waarschijnlijk uit virtuele Joy-Cons, zodat een enkele Joy-Con dwars gebruiken lastig is. Als Pro Controller
  werken SL en SR bij een enkele Joy-Con als L en R.
- Na slaapstand of verbreken is SYNC opnieuw nodig; er wordt niets in de Joy-Con opgeslagen.
- Na drie minuten zonder Joy-Con 2 wordt er rustiger gezocht; verbinden kan dan tot zo'n 15 seconden duren.
- De C-knop bestaat niet op een Switch 1 en doet niets.
- Motion controls: de eerste keer dat de app open is met een verbonden Joy-Con 2, meet hij zelf (6 seconden) hoe HOS de
  bewegingssensor van een virtuele controller uitleest. Opnieuw meten: `-` + `L`. Uitkomst: `motion-mode` in de logmap.
- Log: `sdmc:/switch/joycon2-bridge/log.txt`, het vorige in `log-previous.txt`.

## Bouwen

De overlay gebruikt [libultrahand](https://github.com/ppkantorski/libultrahand) (GPLv2); haal die eerst op:

    git clone https://github.com/ppkantorski/libultrahand overlay/libultrahand
    git -C overlay/libultrahand checkout 7572558d23537a983711b99686fe1f6f5782467c

Daarna met Docker:

    docker run --rm -v "$PWD":/p -w /p devkitpro/devkita64 make pakket

De mappen voor de SD-kaart staan daarna in `pakket/`.

`make test` draait de protocol- en verbindingstests op een gewone pc (alleen gcc nodig).

## Opbouw

- `source/jc2_protocol.c` – Joy-Con 2-protocol, los van de Switch te testen
- `source/motion.c` – beweging omrekenen, rustwaarde van de gyro bijhouden, bewegingstest
- `source/ble_link.c` – zoeken, verbinden en uitlezen via de BLE-functies van HOS
- `source/vpad.c` – virtuele controllers (hid:dbg HDLS)
- `sysmodule/` – het achtergrondprogramma
- `overlay/` – overlay voor Ultrahand/Tesla
- `assets/make_icon.py` – tekent `icon.jpg`
- `app/main.c` – bedieningspaneel

Protocolinformatie: [switch2_controller_research](https://github.com/ndeadly/switch2_controller_research) van ndeadly.
