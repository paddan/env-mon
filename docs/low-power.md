# Låg strömförbrukning med Zigbee

Beräkningarna här gäller Zigbee. Se [Matter över Thread på batteri](#matter-över-thread-på-batteri) för det experimentella Thread-bygget.

Skrivet 2026-12-27. Mätvärden för Zigbee tillagda 2027-01-01. Ändringarna finns i `main`.

Målet är att enheten ska gå över 1 år på batteri utan laddning. Firmwaren är provkörd på hårdvara och fungerar. Strömmen mättes 2027-01-01: loggningen visade cirka 32 µA i vila, 38 ms per lokal mätning och 0,60 s per rapport med Zigbee. Med dessa värden och 3 % självurladdning per månad räcker 1000 mAh användbar kapacitet i knappt 22 månader vid 24 rapporter per dygn. CurrentRangers områdesväxlingar gör viloströmmen osäker; se [mätrapporten](strommatning-2027-01-01.md).

## Kom igång på en annan dator

```sh
git switch main
git pull

brew install uv                                # uv behövs för att installera PlatformIO
uv tool install platformio --python 3.13
brew unlink platformio                         # bara om Homebrews platformio är installerad
uv tool update-shell                           # lägger ~/.local/bin i PATH, öppna sedan en ny terminal

pio test -e native                             # logiktester på datorn
pio run -e esp32c6_zigbee_ed -t upload         # batteribygge
pio run -e esp32c6_zigbee_ed_debug -t upload   # loggar och mäter var 30:e sekund (var 10:e med USB), inte för batteridrift
```

PlatformIO måste köra på Python 3.10–3.14. Homebrews `platformio` använde Python 3.15 när detta skrevs och fungerar inte med den låsta plattformen. `uv` måste därför installeras först. `pio system info` visar vilken Python som används.

## Vad som drog ström

Fynden kommer från genomläsning av projektets kod och av Arduinos Zigbee-bibliotek 3.3.7.

| Fynd | Åtgärd |
| --- | --- |
| Radion startade och anslöt till nätet var 30:e sekund, även när inget hade ändrats | Mätning var 5:e minut med radion av. Radion startar bara när en rapport behövs |
| `Zigbee.begin()` väntar själv på återanslutning. Den fick 120 s som timeout, så gränsen på 15 s användes aldrig | Timeouten på 8 s skickas till `Zigbee.begin()` |
| Ett nät som var borta gav nya försök varje cykel | Väntan mellan försöken dubblas, upp till 1 timme |
| Enheten somnade direkt efter att attributen satts, utan att veta om något skickats | Explicita rapporter. Enheten somnar när koordinatorn har kvitterat, eller efter 1,5 s |
| TX-effekten skulle höjas vid långsam anslutning, men den koden nåddes aldrig vid återanslutning | Effekten börjar på max, höjs när en rapport inte kvitteras och sänks efter tio kvitterade i rad om signalen är starkare än -75 dBm |
| Efter USB-anslutning till en dator stannade enheten vaken för alltid, även utan kabel | Den somnar cirka 10 s efter att kabeln dragits ur |
| Adafruits BME280-bibliotek har över 100 ms fasta väntetider vid varje start | Egen drivrutin med kalibreringen i RTC-minnet. En mätning tar cirka 10 ms |
| Seriekonsol och 200 ms väntan vid varje väckning | Konsolen startar bara vid strömpåslag och knapptryck |
| Utan parkoppling sökte enheten nät i 120 s varje cykel | Nytt försök en gång per dygn, eller direkt vid knapptryck |

Projektet gick dessutom inte att bygga. `platformio.ini` pekade på pioarduinos flytande `stable`, som numera är Arduino 4.0 där API:et `esp_zb_*` är borttaget. Plattformen är därför låst till 55.03.37 (Arduino 3.3.7).

## Så fungerar det nu

1. Timern väcker enheten var 5:e minut. Den läser BME280 med radion av.
2. Finns inget att rapportera somnar den direkt.
3. Annars startar Zigbee, rapporten skickas och enheten somnar när den är kvitterad.

En rapport skickas när något av detta gäller:

- temperaturen har ändrats minst 0,3 °C, luftfuktigheten 2 procentenheter eller lufttrycket 1 hPa, dock högst en rapport var 10:e minut
- det har gått 1 timme sedan förra rapporten
- förra försöket misslyckades

Batteri, RSSI och TX-effekt följer med var 6:e timme.

Knappen på `D2` (GPIO2) väcker enheten ur deep sleep. Ett kort tryck skickar en rapport direkt. Håller man den i 3 sekunder glöms nätverket och en ny parkoppling startar.

När enheten är ansluten till en dator via USB sover den inte, utan mäter och rapporterar var 10:e sekund (`MONITOR_USB_MEASURE_INTERVAL_S`). Anslutningen upptäcks vid strömpåslag, knapptryck eller nästa rapport. En laddare eller powerbank upptäcks inte, eftersom kortet saknar en pinne som känner av USB-spänningen.

Alla värden är inställningar i `include/BoardConfig.h` och kan ändras med `build_flags` i `platformio.ini`.

## Uppmätt förbrukning

Mätt 2027-01-01 på batteribygget `esp32c6_zigbee_ed` med XIAO:s USB frånkopplad. CurrentRanger R3 loggade 20 minuter och fångade två lokala mätningar och två rapporter. Laddningen är korrigerad för starttopparna vid områdesbyte; se [mätrapporten](strommatning-2027-01-01.md#zigbee).

| Post | Uppmätt värde | 24 rapporter/dygn | 144 rapporter/dygn |
| --- | ---: | ---: | ---: |
| Vila inklusive spänningsdelare | 31,7 µA | 278 mAh/år | 278 mAh/år |
| Lokala mätningar | 38 ms, 0,23 µAh | 22 mAh/år (264 st) | 12 mAh/år (144 st) |
| Rapporter | 0,60 s, 10,8 µAh | 95 mAh/år (24 st) | 568 mAh/år (144 st) |
| **Summa** | | **cirka 395 mAh/år** (1,08 mAh/dygn) | **cirka 860 mAh/år** (2,35 mAh/dygn) |

Den tidigare uppskattningen på cirka 620 mAh per år med stabila värden byggde på 15 µA i deep sleep, 0,15 s vid 27 mA per mätning och 1,5 s vid 80 mA per rapport. Mätningen visar att både lokala mätningar och rapporter är billigare, medan viloströmmen är högre. Med okorrigerad råintegration blir summan i stället 517 respektive 956 mAh per år.

Den gamla firmwaren hamnar på cirka 50 000 mAh per år, om varje cykel antas ta 2 s vid 80 mA och 0,5 s vid 27 mA.

Beräknad batteritid, utan och med självurladdning på 3 % per månad:

| Användbar kapacitet | 24 rapporter/dygn, utan | 24 rapporter/dygn, med | 144 rapporter/dygn, utan | 144 rapporter/dygn, med |
| ---: | ---: | ---: | ---: | ---: |
| 1 000 mAh | 925 dygn | 655 dygn | 425 dygn | 354 dygn |
| 1 200 mAh | 1 110 dygn | 747 dygn | 510 dygn | 412 dygn |
| 2 000 mAh | 1 850 dygn | 1 047 dygn | 850 dygn | 615 dygn |

3 % per månad är ett antagande för LiPo, inte uppmätt. Med 2 % räcker 1000 mAh i 721 respektive 375 dygn, med 5 % i 558 respektive 321 dygn. Vid 24 rapporter per dygn räcker 1000 mAh alltså över ett år i hela spannet. Vid 144 rapporter per dygn blir det strax under ett år med 3 %, så där behövs cirka 1040 mAh. 1200 mAh räcker över ett år i hela spannet. Outnyttjad kapacitet ingår inte.

Självurladdningen antas vara proportionell mot den laddning som är kvar:

```text
k              = −ln(1 − självurladdning per månad) / 30,44
Batteritid (d) = ln(1 + k × användbar kapacitet (mAh) / mAh per dygn) / k
```

**Största osäkerheten är viloströmmen och CurrentRangers områdesväxlingar.** Instrumentet växlade återkommande mellan nA- och µA-området, och medelvärdet innehåller transienter från växlingarna. Även starttopparna vid uppvaknande är osäkra. Verifiera viloström och startförlopp med känd last eller fast mätområde, och samla fler än två rapporter innan batteritiden används för dimensionering.

## Beslut och varför

- **Deep sleep i stället för light sleep.** Det förkompilerade Arduino-SDK:t har `CONFIG_PM_ENABLE` avstängt, så stacken kan inte ligga kvar på nätet i automatisk light sleep. Det skulle kräva ett eget SDK-bygge.
- **Lägsta TX-effekt är 8 dBm, inte 0.** Sändning tar några millisekunder per rapport. En förlorad ram kan kosta en sekunds mottagning vid 74 mA, vilket är betydligt dyrare.
- **Stackens gräns för länkkvalitet är borttagen** (`MONITOR_ZIGBEE_MIN_JOIN_LQI` = 0, normalt 32). Uppmätt 2026-12-28 på nedervåningen: koordinatorn hördes på cirka -93 dBm med LQI runt 10, och enheten försökte aldrig ansluta. Utan gränsen anslöt den på 2,7 s och 7 av 8 rapporter kvitterades. Marginalen är liten, så en router i närheten behövs fortfarande.
- **`rx_on_when_idle` är oförändrat**, precis som i Espressifs eget exempel för deep sleep. Att stänga av det kan spara mer, men kan också fördröja kvittenserna och måste provas på hårdvara.
- **Plattformen är låst till 3.3.7**, versionen som var aktuell när koden senast ändrades. En flytt till 4.x kräver att Zigbee-koden skrivs om.

## Hårdvara

- Byt spänningsdelaren från 220k/220k till 1M/1M och sätt 100 nF från `D0` till GND. Det sparar cirka 60 mAh per år, se [batteritid med 1M-delare](#batteritid-med-1m-delare). Delningsförhållandet är detsamma, så koden behöver inte ändras.
- Kontrollera att BME280-kortet saknar strömlysdiod. En sådan drar mer än allt annat tillsammans.
- Mata BME280 från 3V3, så att en eventuell regulator på kortet inte drar egen ström.
- Se till att signalen är bra, med en router i närheten eller extern antenn. Andra har sett XIAO ESP32-C6 ta 10–20 s på sig att återansluta.

### Batteritid med 1M-delare

Beräknat, inte uppmätt. Delaren drar cirka 8,4 µA med 220k/220k och 1,9 µA med 1M/1M, räknat på 3,7 V i snitt. Viloströmmen med Zigbee sjunker då från 31,7 till cirka 25 µA. Självurladdningen är 3 % per månad, som i [tabellen ovan](#uppmätt-förbrukning).

| Användbar kapacitet | 24 rapporter/dygn, 220k | 24 rapporter/dygn, 1M | 144 rapporter/dygn, 220k | 144 rapporter/dygn, 1M |
| ---: | ---: | ---: | ---: | ---: |
| 1 000 mAh | 655 dygn | cirka 735 dygn | 354 dygn | cirka 375 dygn |
| 1 200 mAh | 747 dygn | cirka 835 dygn | 412 dygn | cirka 435 dygn |
| 2 000 mAh | 1 047 dygn | cirka 1 150 dygn | 615 dygn | cirka 650 dygn |

Med Thread gör bytet nästan ingen skillnad: 1000 mAh räcker i cirka 162 i stället för 158 dygn vid 24 rapporter per dygn, och fortfarande i 33 dygn vid 144.

Jämför den rapporterade batterispänningen med en multimeter efter bytet. Läckström i ADC-ingången ger större fel med 1M, omkring 50 mV vid 50 nA. Justera `MONITOR_BATTERY_DIVIDER_RATIO` om det behövs.

## Kvar att göra

- [ ] Flasha debugbygget och kontrollera att BME280-värdena stämmer.
- [ ] Kontrollera i loggen att rapporterna kvitteras: `Report confirmed=0x7/0x7`. Ett lägre första värde betyder att något kluster saknar bindning, och då väntar enheten 1,5 s i onödan varje gång.
- [ ] Notera tiden på samma loggrad och hur lång tid återanslutningen tar.
- [ ] Flasha batteribygget och kontrollera i Home Assistant att värden kommer minst en gång i timmen.
- [ ] Prova knappen: kort tryck och 3 sekunder.
- [ ] Stäng av koordinatorn en stund och kontrollera att enheten hittar tillbaka.
- [x] Mät Zigbee enligt [mätningen med Zigbee](strommatning-2027-01-01.md#zigbee) och uppdatera tabellen ovan.
- [ ] Bestäm batterikapacitet och justera intervallen efter den.

## Källor

- [ESP32-C6-datablad](https://documentation.espressif.com/esp32-c6_datasheet_en.pdf): 802.15.4 drar 74 mA vid mottagning, 119 mA vid sändning på 0 dBm och 305 mA på 20 dBm. CPU vid 160 MHz drar 27 mA.
- [Seeed XIAO ESP32C6](https://wiki.seeedstudio.com/xiao_esp32c6_getting_started): 15 µA i deep sleep för hela kortet.
- [Långsam återanslutning efter deep sleep](https://github.com/espressif/arduino-esp32/discussions/11328), diskussion hos arduino-esp32.


## Matter över Thread på batteri

Bygg och parkoppla `esp32c6_matter_thread_battery` enligt [README](../README.md#thread-on-battery). Kortet går i djupsömn när det saknar USB-anslutning till en dator. `esp32c6_matter_thread` är fortfarande avsett för kontinuerlig matning.

Den förbyggda Arduino-kärnan har `CONFIG_ENABLE_PERSIST_SUBSCRIPTIONS` aktiverad. Automatisk lättsömn och Matter ICD är avstängda. Vid rapportering måste därför kortet ansluta till Thread och Matter återuppta en prenumeration efter omstart. En tom rapportkö visar att stacken är klar med sitt arbete. Kontrollera även att Home Assistant verkligen fått nya mätvärden.

Vid en timmes avtalat maxintervall och `MONITOR_THREAD_REPORT_TIMEOUT_S=30` försöker kortet återansluta senast 3 529 sekunder efter förra rapporten, vaken tid inräknad. Marginalen är 71 sekunder: 35 för återanslutningen och 1 % av intervallet för RC-oscillatorn som mäter sömntiden. Ett kortare avtalat intervall kan ge tätare väckningar även när värdena är stabila.

Den testade XIAO ESP32-C6 återanslöt till Thread efter omstart. Matter-servern återupptog sessionen och Home Assistant registrerade nya värden. Batteribygget sparar den senaste prenumerantens IPv6-adress och port för att påskynda sökningen efter uppvaknande. Matter autentiserar fortfarande styrenheten. Om Home Assistant startar om medan kortet sover kan visningen bli otillgänglig fram till nästa lyckade kontakt.

### Uppmätt tid per rapport

Mätt 2027-01-01 på USB, från omstart till att Home Assistant har kvitterat allt. Signalen var omkring -50 dBm vid en tidigare mätning. För ström och laddning vid matning via BAT, se [mätrapporten med Zigbee-protokoll](strommatning-2027-01-01.md).

| Steg | Tid |
| --- | --- |
| Start och anslutning till Thread | cirka 1,5 s |
| Prenumerationen återupptas | cirka 1 s |
| Alla attribut skickas om, cirka 100 ramar | cirka 3 s |
| Väntan på sista kvittensen innan kortet somnar | 0,4 s (tidigare 1 s) |

Totalt cirka 6 s, mot 0,60 s uppmätt för Zigbee. Mätningen via BAT gav 203 µAh för en Thread-rapport, motsvarande cirka 1 780 mAh per år vid 24 rapporter per dygn. Motsvarande uppmätta värde för Zigbee är 10,8 µAh, cirka 95 mAh per år för rapporterna vid 24 rapporter per dygn.

Med 1000 mAh användbar kapacitet och 3 % självurladdning per månad räcker Thread i 158 dygn vid 24 rapporter per dygn och 33 dygn vid 144. Zigbee räcker i 655 respektive 354 dygn.

Home Assistant prenumererar på alla attribut, och Matter skickar om dem varje gång prenumerationen återupptas. Att bara skicka mätvärdena är därför den största möjliga besparingen som återstår. Matter-biblioteket startade också wifi i onödan. Det är avstängt, men påverkade inte tiden.

Kortet ger upp efter 15 s om ingen styrenhet svarar (`MONITOR_THREAD_CONTACT_TIMEOUT_S`) och efter 30 s om en rapport fastnar. En svag signal ger fler omsändningar och längre tid än i tabellen.

Batteribygget skriver ut tiden (`Report timing`) en gång efter varje start på USB.

### Prov på hårdvara

- [x] Parkoppla med en dator ansluten. Kontrollera att seriemonitorn visar `EnvMon paired, Thread connected`.
- [ ] Parkoppla på batteri. Kontrollera att kortet är vaket tills Home Assistant visar mätvärden och att nästa rapport kommer fram.
- [x] Koppla från datorn. Mät strömmen under djupsömn, en lokal mätning och en hel rapport med återanslutning.
- [ ] Ändra temperaturen minst 0,3 °C. Kontrollera att värdet i Home Assistant ändras efter två mätcykler och att nästa ändring också kommer fram.
- [ ] Kontrollera att enheten är tillgänglig efter mer än en timme med stabila värden. Home Assistant kan visa samma ändringstid för oförändrade värden.
- [ ] Prova kort tryck på D2 och återhämtning efter att gränsroutern varit avstängd.
- [x] Beräkna förbrukningen med uppmätt laddning per rapport. Tiderna för Zigbee ovan gäller bara det bygget.
