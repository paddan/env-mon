# Låg strömförbrukning: fynd, beslut och nästa steg

Skrivet 2026-12-27. Ändringarna finns i `main`.

Målet är att enheten ska gå över 1 år på batteri utan laddning. Enligt beräkningen nedan räcker ett batteri på 2000 mAh eller mer. Firmwaren är provkörd på hårdvara och fungerar, men **ingen ström är uppmätt**, så batteritiden är fortfarande en beräkning.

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

## Beräknad förbrukning

Antaganden: 0,15 s vid 27 mA per mätning, 1,5 s vid 80 mA per rapport och 15 µA i deep sleep.

| Post | mAh per år |
| --- | --- |
| Deep sleep, 15 µA | 131 |
| Spänningsdelare 220k/220k, cirka 9 µA | 77 |
| 288 mätningar per dygn | 118 |
| 24 rapporter per dygn, stabila värden | 292 |
| 144 rapporter per dygn, värsta fall | 1752 |
| **Summa, stabila värden** | **cirka 620** |
| **Summa, värsta fall** | **cirka 2100** |

Den gamla firmwaren hamnar på cirka 50 000 mAh per år, om varje cykel antas ta 2 s vid 80 mA och 0,5 s vid 27 mA.

Självurladdning och outnyttjad kapacitet ingår inte. 1000 mAh kan räcka vid stabila värden, men 2000–3000 mAh är säkrare.

**Den osäkraste siffran är tiden per rapport.** Den beror på hur snabbt enheten återansluter. Tar det 3 s i stället för 1,5 s fördubblas raderna för rapporter.

## Beslut och varför

- **Deep sleep i stället för light sleep.** Det förkompilerade Arduino-SDK:t har `CONFIG_PM_ENABLE` avstängt, så stacken kan inte ligga kvar på nätet i automatisk light sleep. Det skulle kräva ett eget SDK-bygge.
- **Lägsta TX-effekt är 8 dBm, inte 0.** Sändning tar några millisekunder per rapport. En förlorad ram kan kosta en sekunds mottagning vid 74 mA, vilket är betydligt dyrare.
- **Stackens gräns för länkkvalitet är borttagen** (`MONITOR_ZIGBEE_MIN_JOIN_LQI` = 0, normalt 32). Uppmätt 2026-12-28 på nedervåningen: koordinatorn hördes på cirka -93 dBm med LQI runt 10, och enheten försökte aldrig ansluta. Utan gränsen anslöt den på 2,7 s och 7 av 8 rapporter kvitterades. Marginalen är liten, så en router i närheten behövs fortfarande.
- **`rx_on_when_idle` är oförändrat**, precis som i Espressifs eget exempel för deep sleep. Att stänga av det kan spara mer, men kan också fördröja kvittenserna och måste provas på hårdvara.
- **Plattformen är låst till 3.3.7**, versionen som var aktuell när koden senast ändrades. En flytt till 4.x kräver att Zigbee-koden skrivs om.

## Hårdvara

- Byt spänningsdelaren från 220k/220k till 1M/1M och sätt 100 nF från `D0` till GND. Det sparar cirka 60 mAh per år. Delningsförhållandet är detsamma, så koden behöver inte ändras.
- Kontrollera att BME280-kortet saknar strömlysdiod. En sådan drar mer än allt annat tillsammans.
- Mata BME280 från 3V3, så att en eventuell regulator på kortet inte drar egen ström.
- Se till att signalen är bra, med en router i närheten eller extern antenn. Andra har sett XIAO ESP32-C6 ta 10–20 s på sig att återansluta.

## Kvar att göra

- [ ] Flasha debugbygget och kontrollera att BME280-värdena stämmer.
- [ ] Kontrollera i loggen att rapporterna kvitteras: `Report confirmed=0x7/0x7`. Ett lägre första värde betyder att något kluster saknar bindning, och då väntar enheten 1,5 s i onödan varje gång.
- [ ] Notera tiden på samma loggrad och hur lång tid återanslutningen tar.
- [ ] Flasha batteribygget och kontrollera i Home Assistant att värden kommer minst en gång i timmen.
- [ ] Prova knappen: kort tryck och 3 sekunder.
- [ ] Stäng av koordinatorn en stund och kontrollera att enheten hittar tillbaka.
- [ ] Mät strömmen, till exempel med en Nordic PPK2, och uppdatera tabellen ovan.
- [ ] Bestäm batterikapacitet och justera intervallen efter den.

## Källor

- [ESP32-C6-datablad](https://documentation.espressif.com/esp32-c6_datasheet_en.pdf): 802.15.4 drar 74 mA vid mottagning, 119 mA vid sändning på 0 dBm och 305 mA på 20 dBm. CPU vid 160 MHz drar 27 mA.
- [Seeed XIAO ESP32C6](https://wiki.seeedstudio.com/xiao_esp32c6_getting_started): 15 µA i deep sleep för hela kortet.
- [Långsam återanslutning efter deep sleep](https://github.com/espressif/arduino-esp32/discussions/11328), diskussion hos arduino-esp32.
