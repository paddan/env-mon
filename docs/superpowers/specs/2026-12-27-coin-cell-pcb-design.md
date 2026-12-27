# Design: kretskort för knappcellssensorn

**Status: godkänd 2026-12-27. Ändrad 2026-12-28: CR2477 i stället för CR2032.** Underlag: schemat i `hardware/coin-cell/` (revision 0.1) och Ezurios [datablad för BL54L15, version 1.9](https://connectivity-staging.s3.us-east-2.amazonaws.com/2025-06/EZ-DS-BL54L15_v1_9.pdf).

## Syfte

Några få Zigbee-sensorer för temperatur, luftfuktighet och lufttryck, till låg kostnad. Varje sensor ska gå minst ett år på en CR2477 (1000 mAh). Korten löds för hand med lödpasta och varmluft eller värmeplatta.

## Mål

- En färdig KiCad-layout med tillverkningsfiler för kort och stencil.
- Bara SMD-komponenter. Alla små delar sitter på framsidan och löds i en enda uppvärmning.
- Kortet programmeras via J1 med ett nRF54L15-DK.

## Ingår inte

- Firmware för nRF54L15 och låda. De görs separat.
- Fabriksmontering.
- STL- eller STEP-filer.

## Övervägda upplägg

| Upplägg | För- och nackdelar |
| --- | --- |
| **A. BL54L15 och BME280 direkt på kortet (valt)** | Behåller schemat och den billiga modulen. Kräver stencil och värme, och lödningarna går knappt att inspektera |
| B. Modul med lödbara kanter och färdig BME280-modul | Går att löda med kolv, men kräver nytt schema och ett större kort. Pris och kontakter är inte kontrollerade |

## Mekanik

- Två lager, FR4 1,6 mm, **45 × 64 mm**. Ytbehandling ENIG, eftersom en plan yta gör U1 och U2 lättare att löda.
- Bredden kommer från batterihållaren, vars lödytor är 43,2 mm från kant till kant. Den uppfyller också databladets krav på minst 15 mm kort på var sida om modulen.
- Batterihållaren är MPD [BU2477SM-JJ-GTR](https://www.batteryholders.com/uploads/parts/BU2477SM-JJ-GTR/datasheets/BU2477SM-JJ-GTR-datasheet.pdf), 9,9 mm hög. Båda polerna sitter i hållaren, så cellen vilar inte mot kortet. MPD BRX1-2477-SM är lägre och billigare men kräver en separat isolerbricka och en kontaktyta på kortet.
- Längden kommer från batteriet: databladet anger att metall närmare än 20 mm påtagligt försämrar antennen och rekommenderar 30 mm i sidled. Med 64 mm blir avståndet cirka 30 mm.
- Två hål för M2 i änden vid batteriet, så att skruvarna hamnar långt från antennen.

Koordinaterna räknas från hörnet vid antennkanten. X går längs kortsidan och Y längs långsidan.

| Del | Sida | Placering |
| --- | --- | --- |
| U1, modul | Fram | Mitt på antennkanten, X 17,5–27,5, Y 0–14, antennen utåt |
| Kopparfritt område | Båda | Y 0–5, enligt figur 11: de 8,5 mm av U1 som är närmast kontakt 39, och vidare ut till kortkanten på den sidan. Kontakterna 1–4 ligger utanför området |
| C1, C2, C3, Y1 | Fram | Direkt bakom U1. C1 och C2 närmast kontakt 26, Y1 närmast 24 och 25 |
| J1, JP1, SW1, Q1 | Fram | Mitten av kortet, SW1 vid en långsida |
| BT1 | Bak | Centrum X 22,5, Y 47,5, kontakterna åt sidorna |
| U2, BME280 med C4 och C5 | Fram | Vid änden längst från antennen, cirka X 22,5, Y 60 |
| Monteringshål | – | X 4 och X 41, Y 60 |

## Elektriska regler

- Jordplan på baksidan och jordfyllning på framsidan, sammanbundna med vior. Jordvior tätt intill U1:s jordkontakter.
- Ingen oskyddad koppar under U1 utöver lödytorna.
- Ledare minst 0,2 mm, matning minst 0,5 mm där det får plats. Isolationsavstånd minst 0,2 mm.
- Hållarens pluskontakt löper under plastkanten. Under den är baksidan fri från jordkoppar, ledare och vior, så att den inte kan kortslutas genom lödmasken. Jordkopparn hålls också 0,5 mm från den positiva lödytan.
- Q1, JP1 och övriga kopplingar följer schemat.

## Ändringar i schemat (revision 0.2)

- JP1 byts till `PinHeader_1x02_P2.54mm_Vertical_SMD_Pin1Left`. Artikelnummer väljs efter lagerstatus.
- Testpunkter läggs till för VDD, GND, SDA och SCL.
- BT1 byts till MPD BU2477SM-JJ-GTR med eget fotavtryck: två ytor på 5,08 × 5,08 mm med centrumavstånd 38,1 mm.
- U1 får ett eget fotavtryck enligt figur 11 i databladet: 39 ytor på 0,45 × 0,60 mm med 0,75 mm delning, längs tre av modulens kanter.
- PDF, `bom.csv` och README uppdateras.

## Handlödning

- Motstånd och små kondensatorer förblir 0603. Minst 1 mm fritt mellan komponenter, utom avkopplingskondensatorerna som ska sitta tätt.
- Pin 1 och polaritet märks tydligt på kortet.
- Stencil på minst 0,1 mm. Topptemperatur högst 250 °C, med 225–250 °C i 30–50 sekunder.
- BL54L15 är fuktkänslig (MSL4) och ska lödas inom 72 timmar efter att påsen öppnats. Annars ska den torkas i 48 timmar vid 125 °C.
- BT1 löds sist, med kolv.
- Använd flussmedel som inte behöver tvättas bort, och tvätta inte BME280.

## Kontroller

1. ERC och DRC utan fel, och layouten stämmer med schemat.
2. U1:s fotavtryck jämförs mått för mått med figur 11.
3. En utskrift i skala 1:1 jämförs med de riktiga delarna före beställning.
4. Zigbee och strömförbrukning mäts på ett nRF54L15-DK **före beställning**.

## Risker

- **Antennen är avstämd för ett kort på 113 × 63,5 mm.** Räckvidden på ett mindre kort måste provas.
- **Matningen får variera högst 10 mV** för att inte störa radion enligt databladet. En CR2477 med C3 kan ge större dipp under sändning. Mät detta på DK:n med batteri och samma kondensatorer.
- **C3 kan läcka** flera µA av en budget på 5–6 µA. Mät den innan kortet beställs.

- **Hållarens polaritet anges olika i MPD:s två ritningar.** Måttbladet är det som stämmer med cellens konstruktion, eftersom sidokontakten bara kan nå cellens pluspol. Mät polariteten med en cell i en lös hållare före beställning.

## Lämnas till genomförandet

Exakta placeringar inom tabellens områden, ledningsdragning, JP1:s artikelnummer och val av korttillverkare.
