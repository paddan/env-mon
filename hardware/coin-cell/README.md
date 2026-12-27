# Kretskort för CR2032: nRF54L15 och BME280

Schema för en Zigbee-sensor som matas direkt från en CR2032. Målet är minst ett år per batteri.

**Status: schema, revision 0.1.** Kortlayout och firmware för nRF54L15 finns inte än. Firmwaren i det här repot är skriven för ESP32-C6 och går inte att köra på kortet.

- `env-mon-coin.kicad_pro` öppnar projektet i KiCad 8 eller senare
- `env-mon-coin.pdf` är schemat för läsning
- `bom.csv` är komponentlistan

## Anslutningar

| Funktion | Pinne på nRF54L15 | Modulens kontakt |
| --- | --- | --- |
| I²C SCL | P1.11 | 35 |
| I²C SDA | P1.12 | 34 |
| Knapp, aktiv låg med intern pull-up | P1.13 | 33 |
| 32,768 kHz-kristall | P1.00 / P1.01 | 25 / 24 |
| SWDIO / SWDCLK / nRESET | egna pinnar | 5 / 6 / 7 |

BME280 har I²C-adress `0x76`.

## Beslut och varför

- **Ingen regulator.** Modulen klarar 1,7–3,5 V och BME280 1,71–3,6 V, så cellen kan mata dem direkt.
- **Ingen spänningsdelare eller lysdiod.** nRF54L15 kan mäta sin egen matningsspänning internt.
- **Kristallen Y1 är med.** Utan den måste den interna oscillatorn kalibreras minst var 8:e sekund. Y1 är på 9 pF, det högsta som kretsens interna lastkondensatorer klarar.
- **SCL ligger på P1.11** eftersom I²C-klockan måste ligga på ett klockstift. Port P2 har ingen I²C.
- **Knappen ligger på P1.13** eftersom port P2 inte kan väcka kretsen. Det är samma pinne som Button 0 på nRF54L15-DK.
- **Q1 skyddar mot felvänt batteri.** Modulen tål bara -0,3 V.
- **C3 på 100 µF tar radions strömpulser**, enligt [TI:s test av CR2032](https://www.ti.com/lit/pdf/swra349).

## Programmering och strömmätning

J1 har samma pinordning som "Debug out" (P19) på nRF54L15-DK. Kabeln får vara högst 10 cm.

**Låt aldrig batteriet och en debugger mata kortet samtidigt.** Q1 leder åt båda hållen när kortet har spänning, så en debugger som matar kortet laddar CR2032-cellen. Öppna JP1 eller ta ur batteriet först.

Mät strömmen genom att ersätta bygeln på JP1 med en amperemeter, till exempel en Nordic PPK2.

## Kvar att göra

- [ ] Rita fotavtrycket för U1 efter Ezurios datablad. Det saknas i KiCads bibliotek.
- [ ] Mät läckströmmen i C3. Databladsvärden för stora keramiska kondensatorer är ofta garantigränser på flera µA, och hela budgeten är 5–6 µA.
- [ ] Prova Zigbee och strömförbrukning på ett nRF54L15-DK innan kortet beställs, även med koordinatorn avstängd.
- [ ] Rita kortet. Antennen ska ligga vid kortkanten utan koppar under, så långt från batteriet som möjligt. BME280 ska sitta vid en annan kant.
- [ ] Kontrollera lagerstatus för C3 och U1 före beställning.
