# Strömmätning av EnvMon med Matter över Thread och Zigbee

**1 januari 2027 · XIAO ESP32-C6 · batteribyggena på extern matning**

Loggningen visade i genomsnitt **cirka 32 µA i vila** för båda protokollen. En lokal mätning tog 82 ms med Matter över Thread och 38 ms med Zigbee. När kortet rapporterade till Home Assistant var Thread vaket i 6,4 s och förbrukade cirka 203 µAh. Motsvarande Zigbee-rapport tog 0,60 s och förbrukade cirka 10,8 µAh. Vid en rapport i timmen står uppvaknanden med rapport för ungefär **84 % av dygnsförbrukningen för Thread**, mot **24 % för Zigbee**.

Thread-mätningen fångade ett uppvaknande av varje typ under drygt tio minuter. Zigbee-mätningen pågick i 20 minuter och fångade två lokala mätningar och två rapporter. Det räcker för en första jämförelse och batteriuppskattning, inte för att bestämma spridningen. CurrentRangers automatiska områdesväxling gav transienter i båda loggarna, så viloströmmen är preliminär.

## Resultat och jämförelse

| Mätstorhet | Matter över Thread | Zigbee |
| --- | ---: | ---: |
| Medelström i vila | 32,5 µA² | 31,7 µA² |
| Tid för lokal mätning | 82 ms | 38 ms |
| Laddning per lokal mätning | ca 0,6 µAh | ca 0,23 µAh¹ |
| Tid för mätning med rapport | 6,41 s | 0,60 s |
| Laddning per mätning med rapport | 203 µAh | 10,8 µAh¹ |
| Beräknad förbrukning vid 24 rapporter/dygn | 5,83 mAh/dygn | 1,08 mAh/dygn |
| Beräknad förbrukning vid 144 rapporter/dygn | 30,16 mAh/dygn | 2,35 mAh/dygn |

¹ Korrigerat för CurrentRangers starttopp vid områdesbyte. Okorrigerad råintegration ger 1,44 µAh för lokal mätning och 11,46 µAh för rapport; se avsnittet om Zigbee och felkällor.

² Medelvärde av instrumentets logg. Transienter vid CurrentRangers växling mellan nA- och µA-området ingår; värdet är därför preliminärt och inte en kalibrerad mätning av stabil viloström.

## Matter över Thread

### Förlopp, svensk normaltid (CET)

- **19:21:31** startade loggningen. Kortet var redan igång och parkopplat. Kallstart och parkoppling ingår därför inte.
- **19:25:56** vaknade kortet och återgick till vila efter cirka 82 ms. Ingen ny Matter-session syntes på servern. Vi tolkar det som en lokal mätning.
- **19:30:55,85** vaknade kortet efter ytterligare fem minuter. Temperaturen hade ändrats från 23,38 till 29,79 °C. Matter-servern återupptog sessionen 19:30:59. Home Assistant registrerade temperaturen och 3,778 V klockan 19:31:01.
- **19:31:02,26** sjönk strömmen tillbaka till vilonivå. Loggningen fortsatte till 19:32:01.

## Zigbee

- **21:11:40** startade loggningen på batteri med XIAO:s USB-kabel urkopplad. Kortet var redan parkopplat med ZHA som IEEE `58:e6:c5:ff:fe:11:02:a4`. Kallstart och parkoppling ingår därför inte.
- **21:13:36,050** vaknade kortet och skickade en rapport. Home Assistant registrerade 18,39 °C och 42,03 % klockan 21:13:36. Strömmen återgick till vila efter 0,572 s.
- **21:18:35,063** gjorde kortet en lokal mätning i 0,036 s. Inga nya värden kom till Home Assistant.
- **21:23:34,917** skickades nästa rapport. Home Assistant registrerade 21,82 °C och 34,54 % klockan 21:23:35. Aktiv tid var 0,625 s.
- **21:28:33,812** gjordes en lokal mätning i 0,040 s, utan nya värden i Home Assistant.
- **21:31:40** avslutades loggningen. Nästa rapport kom 21:33:35 med 22,24 °C och 33,50 %, utanför den loggade perioden.

De två rapporterna gav nya värden i Home Assistant, medan de två lokala mätningarna inte gjorde det. Fördelningen stämmer med firmwarens femminutersintervall och tio minuters minsta avstånd mellan rapporter.

## Beräknad batteritid

Modellen antar 288 mätningar per dygn, en var femte minut. En rapport ersätter en lokal mätning eftersom rapportförloppet redan inkluderar avläsningen av BME280. Varje lyckad rapport antas kosta lika mycket som de vi fångade.

### Matter över Thread

| Användbar kapacitet | En rapport per timme | En rapport var tionde minut |
| ---: | ---: | ---: |
| 1 000 mAh | 171 dygn | 33 dygn |
| 1 200 mAh | 206 dygn | 40 dygn |
| 2 000 mAh | 343 dygn | 66 dygn |

För R rapporter och L = 288 − R lokala mätningar per dygn gäller

```text
Vila (h)       = 24 − (6,406 × R + 0,0823 × L) / 3600
mAh per dygn   = 0,03254 × vila (h) + 0,000644 × L + 0,20343 × R
Batteritid (d) = användbar kapacitet (mAh) / mAh per dygn
```

Vid 24 rapporter blir det ungefär 0,78 mAh i vila, 0,17 mAh för lokala mätningar och 4,88 mAh för uppvaknanden med rapport per dygn. Det motsvarar totalt cirka 2 130 mAh per år.

### Zigbee

| Användbar kapacitet | En rapport per timme | En rapport var tionde minut |
| ---: | ---: | ---: |
| 1 000 mAh | 925 dygn | 425 dygn |
| 1 200 mAh | 1 110 dygn | 510 dygn |
| 2 000 mAh | 1 850 dygn | 850 dygn |

För Zigbee gäller med samma räknesätt

```text
Vila (h)       = 24 − (0,5986 × R + 0,0381 × L) / 3600
mAh per dygn   = 0,03172 × vila (h) + 0,000228 × L + 0,010815 × R
Batteritid (d) = användbar kapacitet (mAh) / mAh per dygn
```

Vid 24 rapporter blir det ungefär 0,76 mAh i vila, 0,06 mAh för lokala mätningar och 0,26 mAh för uppvaknanden med rapport per dygn. Det motsvarar cirka 395 mAh per år. Vid 144 rapporter blir det cirka 860 mAh per år. Med okorrigerad råintegration blir motsvarande siffror 1,42 och 2,62 mAh per dygn.

Verklig batteritid påverkas av bland annat prenumerationsintervall, radiolänk, återförsök, batterispänning och självurladdning. Inget batteri laddades ur under testet.

## Uppställning och felkällor

- **Firmware** — Git `edc5f24`. Matter över Thread kördes i PlatformIO-miljön `esp32c6_matter_thread_battery`, ordinarie bygge efter felsökning. Zigbee kördes i `esp32c6_zigbee_ed`, batteribygget, med samma BME280 och spänningsdelare. Zigbee-enheten parkopplades med ZHA och visade temperatur, luftfuktighet, tryck, batteri, RSSI, TX-effekt, identifiering och LQI. De lokala testerna passerade 46 av 46.
- **Matning** — Velleman inställd på 4,2 V med 1 A strömgräns. CurrentRanger i serie på plussidan och 470 µF parallellt över BAT vid kortet. XIAO:s USB var urkopplad i båda mätningarna. Mätningen omfattar hela lasten efter instrumentet. Motståndsvärdena verifierades inte. Spänningen vid BAT under Zigbee-lasten mättes inte separat.
- **Thread-instrument** — LowPowerLab CurrentRanger R3 med firmware 1.1.6, automatisk områdesväxling och USB-loggning. 846 392 värden under 630,25 s, cirka 1 343 värden/s. Tidsstämplarna interpolerades inom varje mottaget USB-block.
- **Zigbee-instrument** — CurrentRanger R3 med firmware 1.1.7, AutoRanging påslaget, AutoOff `SMART`, exponentformat och USB-loggning. 1 320 941 värden under 1 200,137 s, cirka 1 101 värden/s, i 1 267 799 mottagna USB-block och utan trasiga rader. ZHA visade senast före mätningen RSSI −77 dBm och TX-effekt 20 dBm.
- **Matningsproblem** — Vid tidigare Thread-försök med 4,0 V registrerade ESP32 en omstart på grund av underspänning. Då låg strömmen ofta kring 50–70 mA utan lyckad rapport. Dessa försök ingår inte i resultaten. Långa ledningar och flera kontakter kan ha bidragit. Kortets rapporterade 3,778 V är ett ADC-värde under drift. Spänningsfallet över ledningarna mättes inte samtidigt.
- **Avbrutna Zigbee-försök** — En tidigare logg innehöll kallstart, parkoppling och två lokala mätningar och avbröts efter 680,5 s när AutoOff stängde av instrumentet. En andra logg stoppades efter 732 s sedan CurrentRanger fastnat i mA-området med negativ baslinje. Ingen av dem används i resultaten.
- **Mätosäkerhet, Thread** — OLED-skärmen visade vita block och instrumentet växlade ofta mellan nA och µA. USB-loggningen fortsatte. De 16 hela sekunderna med enbart µA-området gav 36,7 µA i medel. Dessa sekunder är ett selekterat urval. Behandla viloströmmen som preliminär. Enstaka toppar vid områdesbyte är osäkra. Utan det första toppvärdet ändras den lokala mätningen från 0,64 till 0,55 µAh och rapporten från 203,43 till 203,33 µAh.
- **Mätosäkerhet, Zigbee** — Loggen har 6 630 luckor längre än 20 ms. De är i medel 42 ms, totalt 279 s, och återkommer med cirka 181 ms mellanrum, vilket sammanfaller med OLED-uppdateringens 180 ms intervall i firmware 1.1.7. Tidsstämplarna interpolerades inom mottagna USB-block. Trapezoidintegrationen bryggar luckorna men kan missa korta strömtoppar.
- **Områdesbyten i vila** — I båda loggarna växlade CurrentRanger återkommande mellan nA- och µA-området. I Zigbee-loggen visade nA-området en långsam ramp mot cirka 3 µA, medan varje µA-period började kring 2 100 µA och klingade av. Dessa transienter är instrumentbeteende och ingår i medelvärdet på samma sätt som för Thread. Det förklarar varför viloströmmen är osäker och måste verifieras med känd last eller fast mätområde.
- **Starttoppar vid uppvaknande** — Zigbee-förloppen börjar med 0,55–1,39 A i 0,7–5,5 ms, sannolikt en följd av områdesbytet till mA. Rå integration ger 1,44 µAh lokalt och 11,46 µAh för rapport. Om integrationen i stället börjar vid första värdet under 100 mA blir resultatet 0,23 respektive 10,8 µAh. Skillnaden är störst för de korta lokala mätningarna. Threads toppar är också osäkra enligt ovan.

## Mätdata och analysmetod

[Medelvärden per sekund för Thread](measurements/2027-01-01-thread-seconds.csv) och [rådata kring Threads två uppvaknanden](measurements/2027-01-01-thread-events.csv) ingår i projektet. För Zigbee finns [medelvärden per sekund](measurements/2027-01-01-zigbee-seconds.csv) och [rådata kring de fyra uppvaknandena](measurements/2027-01-01-zigbee-events.csv). De fullständiga råloggarna ligger lokalt i `build/measurements/thread42-1798827691.csv` och `build/measurements/zigbee-1798834299.csv` utanför versionshanteringen. Tiden i Thread-filerna räknas från 19:21:31,557 CET och i Zigbee-filerna från 21:11:40,107 CET.

1. Gruppera strömvärden över 5 mA till ett förlopp om avståndet mellan dem är högst 0,6 s. Aktiv tid är tiden mellan första och sista värdet över tröskeln.
2. Integrera strömmen med trapetsregeln från 20 ms före till 250 ms efter förloppet. Använd rådata i ampere och sekunder. Multiplicera resultatet i amperesekunder med 1 000 000 / 3 600 för att få µAh. Integrera utdragen var för sig. För Zigbee börjar den korrigerade integrationen i stället vid första värdet under 100 mA, eftersom starttopparna annars dominerar. Thread redovisas som tidigare utan den korrigeringen.
3. Beräkna viloströmmen som medelvärdet av sekundmedelvärden. Uteslut sekunder som överlappar ett förlopp eller ligger inom 0,5 s från det. För Thread krävdes fler än 1 200 prover per sekund; kvar blev 619 sekunder. För Zigbee krävdes fler än 1 000 prover eftersom loggningen har färre prover per sekund; kvar blev 1 191 sekunder. Zigbee-loggens median för sekundmedelvärdet var 38,0 µA.

## Fortsatt provning

1. Kalibrera CurrentRanger med en känd last i både µA- och mA-området. Försök låsa µA-området för viloströmmen så att nA/µA-växlingarnas transienter kan skiljas från lasten.
2. Samla minst tio lokala mätningar och tio bekräftade rapporter per protokoll. Variera temperaturen mellan rapporterna och kontrollera mottagningen i Home Assistant.
3. Redovisa spridning, misslyckade försök och omsändningar separat. Mät spänningen vid BAT under last och jämför batteriets verkliga urladdning med modellen.
