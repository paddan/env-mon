# Varför parkopplingen med iPhone misslyckas

Skrivet 2026-12-31, uppdaterat 2027-01-01. Gäller båda Thread-byggena.

## Slutsats

Det fanns ett fel på EnvMons sida, och det är nu rättat i koden. När telefonen ber EnvMon söka efter Thread-nät och sökningen inte hittar något svarar EnvMon med ett fel i stället för en tom lista. Då avbryts parkopplingen.

Felet förklarar två av gårdagens misslyckade försök. Det fanns kvar i firmwaren och kunde slå till igen när en sökning missade nätet.

**Parkopplingen lyckades på första försöket 2027-01-01** med den rättade firmwaren och Multicast to Unicast avstängt i UniFi. Kortet var anslutet till Thread cirka 15 sekunder efter att telefonen fått kontakt. Loggen visar inte om den nya omsökningen behövdes, så det går inte att säga vilken av ändringarna som avgjorde.

## Vad som händer

1. Telefonen ansluter via Bluetooth och ber EnvMon söka efter Thread-nät.
2. Bluetooth och Thread delar på en enda radio i ESP32-C6. Även de lyckade sökningarna i loggen fick bara ett svar var, så marginalen är liten.
3. Hittar sökningen inget nät ber Matter-biblioteket om 0 byte minne för den tomma listan. I ESP-IDF ger det ett nollvärde, och Matter tolkar det som att minnet är slut.
4. Telefonen får felkod i stället för en lista, och Bluetooth-anslutningen avslutas.

Loggen från 2026-12-30 visar det två gånger, 09:20:28 och 09:22:15:

```text
09:22:10  telefonen läser uppgifter från EnvMon
09:22:15  Adding response failed: b. Returning failure instead.
09:22:15  Cluster=0x0000_0031 Command=0x0000_0000 status 0x01
09:22:15  ble_gap_terminate() failed: 48
```

`b` betyder slut på minne och `0x31`/`0x00` är nätverkssökningen. EnvMon hade över 80 kB ledigt i mätningen strax efteråt. Jag har följt samma väg i den byggda firmwarens maskinkod, och den ger just felkod `b` när listan är tom.

Felet finns kvar i [Matters aktuella källkod](https://github.com/project-chip/connectedhomeip/blob/master/src/app/clusters/network-commissioning/ThreadScanResponse.cpp). Jag vet inte hur Eve har löst det i sin firmware.

## Vad jag har ändrat

- **En tom sökning görs om en gång** innan telefonen får svar. Två sökningar tar ungefär 10 sekunder, vilket är den tid EnvMon uppger för telefonen.
- **En tom lista skickas som en tom lista**, inte som ett fel. Hur iPhone reagerar på en tom lista är inte provat.

Ändringarna finns i `src/MatterThread.cpp`, `platformio.ini` och `lib/report-policy/include/thread_scan_retry.h`, med tester i `test/test_native/test_main.cpp`.

| Kontroll | Resultat |
|---|---|
| Tester på datorn | 44 av 44 godkända, varav 3 nya |
| Bygge, vanlig Thread och batteri | Båda klara |
| Ändringen används i den byggda firmwaren | Bekräftat i båda byggena |
| Simulering av sökningen med den riktiga koden | 5 av 5 fall rätt |
| Parkoppling med iPhone | Lyckades 2027-01-01, före ändringen som stänger av wifi |
| Parkoppling med wifi avstängt | **Inte provad** |

## Gör så här

1. Koppla ur ahora-link-kortet och anslut EnvMon med USB.
2. Ladda upp batteribygget:

   ```sh
   pio run -e esp32c6_matter_thread_battery -t upload
   ```

3. Ta bort den gamla EnvMon-enheten i Home Assistant om den finns kvar. Tryck sedan RESET tre gånger enligt README.
4. Stäng av och slå på wifi på telefonen, och håll skärmen tänd.
5. Starta `pio device monitor -b 115200` och parkoppla med den befintliga etiketten. Den gäller fortfarande.

Låt USB sitta kvar under första försöket. Då sover kortet inte och felen syns i loggen.

## Om det ändå misslyckas

| I loggen | Betyder |
|---|---|
| `Adding response failed: b` | Sökfelet finns kvar och min rättning räcker inte. |
| `Msg Retransmission ... failure` och `CASESession timed out` | EnvMon är med i Thread men får inget svar från telefonen. Se README, "Pairing stops after Bluetooth". |
| `Cannot start Thread event loop` | Thread startade inte på kortet. |
| Inget av detta, och telefonen ger upp direkt | EnvMon hittade troligen inget Thread-nät. Flytta kortet närmare en border router. |

Försöken 10:27–10:33 i går var av den andra typen. Där var Thread anslutet men telefonen svarade inte på IPv6 förrän dess wifi startats om. Det är ett annat fel, och den här ändringen påverkar det inte.

## Annat jag hittade

- **Wifi startades trots att bygget bara använder Thread.** Det är avstängt sedan 2027-01-01. Varken rapporttiden eller antalet omsändningar ändrades, så wifi var inte orsaken till dem. Ett redan parkopplat kort återansluter som förut, men en ny parkoppling är inte provad.
- **Kort ur samma serie får samma Matter-kod för urskiljning.** Koden (discriminator) räknas fram ur en del av adressen som är lika på korten. Telefonen kan därför välja fel kort om två är i parkopplingsläge samtidigt. Ha bara ett i taget i det läget. En rättning gör redan utskrivna etiketter ogiltiga.
- **Batteribygget kan eventuellt somna för tidigt.** Om iPhone själv börjar prenumerera på värden innan Home Assistant har lagts till kan kortet somna mitt i. Jag har inte sett det hända, och det kan inte ske med USB till datorn.
- **Orsaken till gårdagens stopp i Thread-starten.** Batteribygget sparar att kortet är en slutenhet. Vid nästa start försöker biblioteket göra det till router, misslyckas och hoppar över resten av Thread-starten. Den reservstart som lades till i går hanterar det.
