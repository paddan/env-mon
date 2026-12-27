# Kretskort för CR2477: nRF54L15 och BME280

Schema och kortlayout för en Zigbee-sensor som matas direkt från en CR2477. Målet är minst ett år per batteri.

**Status: revision 0.2, inte beställd eller provad.** Gå igenom [Före beställning](#före-beställning) först. Firmware för nRF54L15 finns inte än. Firmwaren i det här repot är skriven för ESP32-C6 och går inte att köra på kortet.

- `env-mon-coin.kicad_pro` öppnar projektet i KiCad 10 eller senare
- `env-mon-coin.kicad_pcb` är layouten, 45 × 64 mm
- `env-mon-coin.pdf` är schemat för läsning
- `bom.csv` är komponentlistan
- `env-mon-coin.pretty/` innehåller fotavtrycken för U1 och BT1
- `tests/` kontrollerar schema, fotavtryck och layout

## Anslutningar

| Funktion | Pinne på nRF54L15 | Modulens kontakt |
| --- | --- | --- |
| I²C SCL | P1.11 | 35 |
| I²C SDA | P1.12 | 34 |
| Knapp, aktiv låg med intern pull-up | P1.13 | 33 |
| 32,768 kHz-kristall | P1.00 / P1.01 | 25 / 24 |
| SWDIO / SWDCLK / nRESET | egna pinnar | 5 / 6 / 7 |

BME280 har I²C-adress `0x76`. Testpunkterna TP1–TP4 är VDD, GND, SDA och SCL.

## Beslut och varför

- **Ingen regulator.** Modulen klarar 1,7–3,5 V och BME280 1,71–3,6 V, så cellen kan mata dem direkt.
- **Ingen spänningsdelare eller lysdiod.** nRF54L15 kan mäta sin egen matningsspänning internt.
- **Kristallen Y1 är med.** Utan den måste den interna oscillatorn kalibreras minst var 8:e sekund. Y1 är på 9 pF, det högsta som kretsens interna lastkondensatorer klarar.
- **SCL ligger på P1.11** eftersom I²C-klockan måste ligga på ett klockstift. Port P2 har ingen I²C.
- **Knappen ligger på P1.13** eftersom port P2 inte kan väcka kretsen. Det är samma pinne som Button 0 på nRF54L15-DK.
- **Q1 skyddar mot felvänt batteri.** Modulen tål bara -0,3 V.
- **CR2477 i stället för CR2032.** Den rymmer ungefär 1000 mAh mot 225 mAh. Köp inte CR2477N, som är en annan variant.
- **Batteriet sitter på baksidan, långt från antennen.** Metall närmare än 20 mm försämrar räckvidden påtagligt. Avståndet är cirka 30 mm.
- **C3 på 100 µF tar radions strömpulser**, enligt [TI:s test av CR2032](https://www.ti.com/lit/pdf/swra349).

## Programmering och strömmätning

J1 har samma pinordning som "Debug out" (P19) på nRF54L15-DK. Kabeln får vara högst 10 cm.

Kortet måste ha egen matning, 1,8–3,6 V. DK:n använder stift 1 på P19 som spänningsreferens och matar inte kortet därifrån, [enligt en ingenjör på Nordic](https://devzone.nordicsemi.com/f/nordic-q-a/119704/how-to-use-nrf54l15dk-to-programming-the-external-nrf54l15-customer-board/551226). [Nordics guide](https://docs.nordicsemi.com/bundle/ug_nrf54l15_dk/page/UG/nRF54L15_DK/program_debug/debug_out_ext_board.html) är mindre tydlig. Mät därför stift 1 på P19 mot jord innan du ansluter kabeln första gången.

| Stift 1 på P19 | Gör så här |
| --- | --- |
| Ingen spänning | Programmera med batteriet i och bygeln på JP1 |
| Spänning | Ta av bygeln på JP1 innan du ansluter kabeln |

**Mata aldrig kortet från två håll samtidigt.** Q1 leder åt båda hållen när kortet har spänning, så extern matning laddar batteriet, som inte får laddas. Ta av bygeln på JP1 eller ta ur batteriet innan du matar kortet via TP1 och TP2 eller via J1.

Mät strömmen genom att ersätta bygeln på JP1 med en amperemeter, till exempel en Nordic PPK2.

## Kontroller och tillverkningsfiler

Kör kommandona från den här mappen. Testerna behöver KiCads egen Python:

```bash
/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3 -m unittest discover -s tests
```

```bash
kicad-cli sch erc --severity-all --exit-code-violations -o /dev/null env-mon-coin.kicad_sch
```

```bash
kicad-cli pcb drc --schematic-parity --severity-all --refill-zones --save-board --exit-code-violations -o /dev/null env-mon-coin.kicad_pcb
```

Tillverkningsfilerna hamnar i `fab/`, som git ignorerar. Skapa om dem efter varje ändring av layouten:

```bash
rm -rf fab && mkdir fab
```

```bash
kicad-cli pcb export gerbers -o fab/ --layers F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,F.Paste,Edge.Cuts env-mon-coin.kicad_pcb
```

```bash
kicad-cli pcb export drill -o fab/ --format excellon env-mon-coin.kicad_pcb
```

```bash
(cd fab && zip env-mon-coin-gerber.zip *.g* *.drl)
```

```bash
kicad-cli pcb export pdf --mode-single --scale 1 -o fab/env-mon-coin-framsida-1-1.pdf --layers F.Cu,F.Mask,F.Silkscreen,F.Courtyard,Edge.Cuts env-mon-coin.kicad_pcb
```

```bash
kicad-cli pcb export pdf --mode-single --scale 1 --mirror -o fab/env-mon-coin-baksida-1-1.pdf --layers B.Cu,B.Mask,B.Silkscreen,B.Courtyard,Edge.Cuts env-mon-coin.kicad_pcb
```

## Före beställning

- [ ] Skriv ut båda PDF-filerna i `fab/` i skala 100 % och mät konturen till 45 × 64 mm. Lägg de riktiga delarna på utskrifterna, med batterihållaren på baksidan.
- [ ] **Kontrollera batterihållarens polaritet.** Lägg en cell i en lös hållare och mät. Den korta kontakten ska vara plus och den långa fjädern i botten minus. MPD:s två ritningar anger olika, och kortet följer [måttbladet](https://www.batteryholders.com/uploads/parts/BU2477SM-JJ-GTR/datasheets/BU2477SM-JJ-GTR-datasheet.pdf).
- [ ] Välj en ytmonterad stiftlist till JP1 som passar fotavtrycket: 1×2, 2,54 mm, stift 1 åt vänster.
- [ ] Mät läckströmmen i C3 vid 3 V. Databladsvärden för stora keramiska kondensatorer är ofta garantigränser på flera µA, och hela budgeten är 5–6 µA.
- [ ] Mät hur mycket matningen varierar på ett nRF54L15-DK med CR2477 och samma kondensatorer medan radion sänder. Modulens gräns är 10 mV.
- [ ] Prova Zigbee och strömförbrukning på ett nRF54L15-DK, även med koordinatorn avstängd.
- [ ] Kontrollera lagerstatus för C3, U1 och BT1.

## Beställning

| Val | Värde |
| --- | --- |
| Fil | `fab/env-mon-coin-gerber.zip` |
| Lager och tjocklek | 2 lager, FR4 1,6 mm |
| Storlek | 45 × 64 mm |
| Ytbehandling | ENIG |
| Minsta ledare, isolation och hål | 0,2 mm, 0,2 mm och 0,3 mm |
| Stencil | Framsidan (`F_Paste`), minst 0,1 mm tjock |

## Lödning

1. Löd U1 inom 72 timmar efter att fuktpåsen öppnats. Torka den annars i 48 timmar vid 125 °C, utanför plastbandet som den levereras i.
2. Stryk lödpasta genom stencilen på framsidan. Använd flussmedel som inte behöver tvättas bort.
3. Placera alla delar på framsidan. Vänd U1 med antennen ut mot kortkanten. Kontakt 1 är märkt på U2 och J1.
4. Värm till 130–180 °C i 60–120 sekunder och sedan till 225–250 °C i 30–50 sekunder. Gå aldrig över 250 °C.
5. Tvätta inte kortet, eftersom BME280 kan skadas.
6. Mät med multimeter att VDD (TP1) och GND (TP2) inte är kortslutna.
7. Löd BT1 på baksidan med kolv. Hållaren passar åt båda hållen: den korta kontakten ska ligga vid `+` och den långa fjädern vid `-`.
8. Lämna JP1 öppen, sätt i cellen med pluspolen utåt och mät cirka 3 V mellan stift 1 på JP1 och TP2. Sätt bygeln först då.

Räckvidden måste provas på det färdiga kortet. Modulens antenn är avstämd för ett kort på 113 × 63,5 mm.
