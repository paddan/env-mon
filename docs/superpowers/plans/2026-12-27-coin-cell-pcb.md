# Kretskort för knappcellssensorn: genomförandeplan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Mål:** en färdig KiCad-layout med tillverkningsfiler för ett handlött SMD-kort med BL54L15, BME280 och CR2477.

**Upplägg:** schemat uppdateras först, sedan fotavtrycket för U1 och sist layouten. Första versionen av layouten skapas med ett engångsskript i KiCads Python. Skriptet sparas inte i repot, därefter är `.kicad_pcb` originalet. Måttkraven kontrolleras med tester mot de sparade filerna.

**Verktyg:** KiCad 10.0.9, `kicad-cli`, KiCads Python 3.9 med `pcbnew`, `unittest`.

**Design:** `docs/superpowers/specs/2026-12-27-coin-cell-pcb-design.md`

## Global Constraints

- Kort: 45 × 64 mm, två lager, FR4 1,6 mm, ENIG. Bara SMD-komponenter.
- Bara BT1 på baksidan, allt annat på framsidan.
- Ledare minst 0,2 mm, matning 0,5 mm där det får plats, isolation minst 0,2 mm.
- Minst 1 mm mellan komponenter, utom avkopplingskondensatorerna.
- Skapa inga STL- eller STEP-filer.
- Text på kortet och i dokumentationen är på svenska.
- Arbeta på grenen `coin-cell-pcb`. Lägg till filer med sökväg i varje commit: de borttagna STL-filerna i `enclosure/` hör inte hit.
- Kör testerna från `hardware/coin-cell/`:

```bash
/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3 -m unittest discover -s tests -v
```

**Koordinater:** kortets (0, 0) är hörnet vid antennkanten och ligger på (50, 50) mm i KiCad. X går längs kortsidan, Y nedåt längs långsidan.

## Review Focus

1. **U1 spegelvänd eller felroterad:** kontakt 1 ska ligga till höger och kontakt 39 till vänster, sett framifrån med antennen uppåt. Test i uppgift 3.
2. **Batteriet felvänt efter spegling till baksidan:** yta 1 ska vara `VBAT_CELL` och yta 2 `GND`, med `+` och `−` tryckt intill rätt yta. Test i uppgift 3.
3. **Hållarens pluskontakt kortsluts mot jord:** ingen koppar på baksidan under kontakten. Test i uppgift 3.
4. **Koppar under antennen efter att zonerna fyllts:** området ska vara tomt på båda lagren. Test i uppgift 3.
5. **Delar som krockar med hållaren eller skruvarna:** skyddsytorna får inte överlappa. Kontrolleras av DRC i uppgift 3.

## Filer

| Fil i `hardware/coin-cell/` | Ansvar |
| --- | --- |
| `env-mon-coin.kicad_sch`, `.kicad_sym` | Schema 0.2 med testpunkter och fotavtryck |
| `env-mon-coin.pretty/BL54L15.kicad_mod` | Fotavtryck för U1 |
| `env-mon-coin.pretty/MPD_BU2477SM-JJ-GTR.kicad_mod` | Fotavtryck för BT1 |
| `fp-lib-table` | Pekar ut `env-mon-coin.pretty` via `${KIPRJMOD}` |
| `env-mon-coin.kicad_pro` | Designregler och nätklasser |
| `env-mon-coin.kicad_pcb` | Layouten |
| `tests/test_schematic.py`, `test_footprint.py`, `test_layout.py` | Kontroller |
| `fab/` | Genererade tillverkningsfiler, ignoreras av git |

---

### Task 1: Schema 0.2

**Filer:** ändra `env-mon-coin.kicad_sch`, `env-mon-coin.kicad_sym`, `bom.csv`, `env-mon-coin.pdf`. Skapa `tests/test_schematic.py`.

**Ger:** TP1 = `VDD`, TP2 = `GND`, TP3 = `SDA`, TP4 = `SCL`. U1 har fotavtrycket `env-mon-coin:BL54L15`.

- [ ] **Steg 1: Skriv testet.** Exportera nätlistan med `kicad-cli sch export netlist --format kicadsexpr` till en temporär fil och kontrollera:

```python
self.assertEqual(net_of("TP1", "1"), "VDD")
self.assertEqual(net_of("TP2", "1"), "GND")
self.assertEqual(net_of("TP3", "1"), "/SDA")
self.assertEqual(net_of("TP4", "1"), "/SCL")
self.assertEqual(footprint_of("U1"), "env-mon-coin:BL54L15")
self.assertEqual(footprint_of("JP1"),
    "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical_SMD_Pin1Left")
for ref in all_refs():
    self.assertNotEqual(footprint_of(ref), "", ref)
```

- [ ] **Steg 2: Kör testet.** Väntat: fel, TP1 saknas.
- [ ] **Steg 3: Ändra schemat.** Lägg till symbolen `TestPoint` (en passiv kontakt, nummer 1) i symbolbiblioteket och fyra exemplar i schemat, med `in_bom no` och fotavtrycket `TestPoint:TestPoint_Pad_D1.5mm`. Sätt fotavtrycken för U1 och JP1. Sätt revision 0.2.
- [ ] **Steg 4: Uppdatera `bom.csv`.** Nytt fotavtryck för U1 och JP1. Töm artikelnumret för JP1, eftersom Würth 61300211121 är hålmonterad.
- [ ] **Steg 5: Kör testet och ERC.** Väntat: godkänt och 0 regelbrott.

```bash
kicad-cli sch erc --severity-all --exit-code-violations -o /dev/null env-mon-coin.kicad_sch
```

- [ ] **Steg 6: Exportera PDF:en på nytt** och kontrollera visuellt att inga texter krockar.
- [ ] **Steg 7: Commit:** `Add test points and SMD jumper to the CR2032 board`

### Task 2: Fotavtryck för BL54L15

**Filer:** skapa `env-mon-coin.pretty/BL54L15.kicad_mod`, `fp-lib-table` och `tests/test_footprint.py`.

**Ger:** fotavtrycket `BL54L15` med origo i modulens mitt och antennen mot +X.

Mått från figur 11 i databladet, i mm med Y nedåt:

| Kontakter | X | Y | Storlek X × Y |
| --- | --- | --- | --- |
| 1–16 | 4,80 − 0,75·(n − 1) | 4,497 | 0,45 × 0,60 |
| 17–27 | −6,50 | 3,75 − 0,75·(n − 17) | 0,60 × 0,45 |
| 28–39 | −6,45 + 0,75·(n − 28) | −4,497 | 0,45 × 0,60 |

- [ ] **Steg 1: Skriv testet.** Ladda med `pcbnew.FootprintLoad`. Kontrollera att det finns exakt 39 ytor med nummer 1–39 och att alla lägen och storlekar följer tabellen, med tolerans 0,005 mm. Kontrollera också:

```python
self.assertPad("1", 4.80, 4.497)
self.assertPad("16", -6.45, 4.497)
self.assertPad("17", -6.50, 3.75)
self.assertPad("27", -6.50, -3.75)
self.assertPad("28", -6.45, -4.497)
self.assertPad("39", 1.80, -4.497)
```

- [ ] **Steg 2: Kör testet.** Väntat: fel, fotavtrycket saknas.
- [ ] **Steg 3: Skapa fotavtrycket.** Ytorna ligger på `F.Cu`, `F.Mask` och `F.Paste`. Lägg modulens kontur 14 × 10 mm på `F.Fab`, en skyddsyta med 0,25 mm marginal på `F.CrtYd` och en tydlig markering för kontakt 1 på `F.Silkscreen`, utanför modulen. Lägg till en förbudsyta på alla kopparlager: X 2,0–7,0 och Y −5,0–3,5. Den förbjuder ledare, vior och kopparfyllning men tillåter lödytor, eftersom kontakt 39 går 0,025 mm in i området.
- [ ] **Steg 4: Kör testet.** Väntat: godkänt.
- [ ] **Steg 5: Rendera fotavtrycket** med `kicad-cli fp export svg` och jämför med figur 11.
- [ ] **Steg 6: Commit:** `Add BL54L15 footprint`

### Task 2b: Byte till CR2477

**Filer:** ändra schema, `bom.csv`, PDF och `tests/test_schematic.py`. Skapa `env-mon-coin.pretty/MPD_BU2477SM-JJ-GTR.kicad_mod` och utöka `tests/test_footprint.py`.

**Ger:** fotavtrycket `MPD_BU2477SM-JJ-GTR` med origo i cellens mitt, yta 1 (plus) vid X = 19,05 och yta 2 (minus) vid X = −19,05.

- [ ] **Steg 1: Skriv testerna.** BT1 har fotavtrycket `env-mon-coin:MPD_BU2477SM-JJ-GTR`. Ytorna är 5,08 × 5,08 mm. En förbudsyta på samma sida som hållaren täcker X 9,0–16,2 och Y −3,0–3,0 och förbjuder ledare, vior och kopparfyllning.
- [ ] **Steg 2: Kör testerna.** Väntat: fel.
- [ ] **Steg 3: Skapa fotavtrycket och uppdatera schemat:** värde, tillverkare, artikelnummer, rubrik och anteckningar.
- [ ] **Steg 4: Kör testerna och ERC.** Väntat: godkänt och 0 regelbrott.
- [ ] **Steg 5: Commit:** `Switch the coin cell board to CR2477`

### Task 3: Layout

**Filer:** skapa `env-mon-coin.kicad_pcb` och `tests/test_layout.py`. Ändra `env-mon-coin.kicad_pro`.

**Använder:** fotavtrycket från uppgift 2 och näten från uppgift 1.

Fasta placeringar. Övriga delar följer områdena i designens tabell.

| Del | X, Y | Läge |
| --- | --- | --- |
| U1 | 22,5, 7 | Roterad 90°, antennen mot Y = 0 |
| BT1 | 22,5, 47,5 | Baksidan, lödytorna åt sidorna |
| U2 | 22,5, 60 | Framsidan |
| Monteringshål | 4, 60 och 41, 60 | `MountingHole:MountingHole_2.2mm_M2` |

- [ ] **Steg 1: Skriv testerna** mot den sparade filen, med koordinater relativt kortets hörn:

```python
def test_outline(self):            # 45 x 64 mm, tolerans 0.01
def test_sides(self):              # BT1 på B.Cu, alla andra fotavtryck på F.Cu
def test_u1_orientation(self):     # kontakt 1 vid (26.997, 2.20), kontakt 39 vid (18.003, 5.20)
def test_battery_polarity(self):   # BT1 yta "1" = /VBAT_CELL, yta "2" = GND
def test_battery_contact_clearance(self):  # B.Cu: bara /VBAT_CELL under pluskontakten
def test_antenna_keepout(self):    # F.Cu och B.Cu: inga ledare, vior eller fyllda zoner i X 0-26, Y 0-5
def test_battery_distance(self):   # avstånd från Y = 5 till cellens kant (radie 12.25) minst 30 mm
def test_u2_net_map(self):         # U2: 1, 5, 7 = GND; 2, 6, 8 = VDD; 3 = /SDA; 4 = /SCL
def test_j1_net_map(self):         # J1: 1 = VDD; 2 = /SWDIO; 4 = /SWDCLK; 10 = /nRESET; 3, 5, 9 = GND
def test_power_track_width(self):  # VDD, VBAT, VBAT_CELL: 0.5 mm, utom högst 3 mm intill U1 och U2
```

- [ ] **Steg 2: Kör testerna.** Väntat: fel, layouten saknas.
- [ ] **Steg 3: Sätt designreglerna** i `.kicad_pro`: isolation 0,2 mm, ledare minst 0,2 mm, kopparavstånd till kortkant 0,3 mm, via 0,6 mm med hål 0,3 mm. Nätklassen `Default` har 0,25 mm ledare. Klassen `Power` har 0,5 mm och gäller `VDD`, `/VBAT` och `/VBAT_CELL`.
- [ ] **Steg 4: Placera delarna.** Kortkontur, monteringshål och alla fotavtryck kopplade till schemats symboler. U1:s I²C-kontakter hamnar till vänster och SWD-kontakterna till höger, så lägg J1 till höger och SW1 till vänster.
- [ ] **Steg 5: Rita förbudsytorna.** Antennområdet förlängs från U1 till X = 0. Ytan under hållarens pluskontakt följer med fotavtrycket för BT1.
- [ ] **Steg 6: Dra ledningarna.** Börja med Y1 och avkopplingen av U1, sedan matningen `BT1 → Q1 → JP1 → VDD`, sedan I²C, SWD och knappen. Håll baksidan så fri från ledare som möjligt.
- [ ] **Steg 7: Lägg jordzonerna** på båda lagren. Jordvior tätt intill U1:s kontakter 1, 16, 27 och 39.
- [ ] **Steg 8: Märk kortet:** plus och minus vid BT1, kontakt 1 på U1, U2 och J1, namn på testpunkterna, `EnvMon CR2477 rev 0.2` samt `Öppna JP1 före programmering`.
- [ ] **Steg 9: Kör testerna och DRC.** Väntat: godkänt och 0 regelbrott. Tysta ingen regel utan att skriva skälet i README.

```bash
kicad-cli pcb drc --schematic-parity --severity-all --refill-zones --save-board --exit-code-violations -o /dev/null env-mon-coin.kicad_pcb
```

- [ ] **Steg 10: Rendera båda sidorna** med `kicad-cli pcb render` och granska placering, texter och lödbarhet.
- [ ] **Steg 11: Commit:** `Add PCB layout for the CR2477 board`

### Task 4: Tillverkningsfiler och dokumentation

**Filer:** ändra `hardware/coin-cell/README.md`, `README.md` och `.gitignore`.

- [ ] **Steg 1: Ignorera `hardware/coin-cell/fab/`** i `.gitignore`.
- [ ] **Steg 2: Skapa filerna i `fab/`:** Gerber för `F.Cu`, `B.Cu`, `F.Mask`, `B.Mask`, `F.Silkscreen`, `B.Silkscreen`, `F.Paste` och `Edge.Cuts`, borrfil i Excellon-format samt en zip med allt. Skapa också en PDF i skala 1:1 av framsidan.
- [ ] **Steg 3: Kontrollera innehållet.** `F.Paste` ska ha öppningar för U1 och U2. Konturen ska vara 45 × 64 mm.
- [ ] **Steg 4: Uppdatera `hardware/coin-cell/README.md`:** revision 0.2, kommandona för test och tillverkningsfiler, beställningsdata (två lager, 1,6 mm, ENIG, stencil minst 0,1 mm) och lödordningen med temperaturer och fukthantering från designen. Stryk de punkter under "Kvar att göra" som är klara och lägg till mätningarna i uppgift 5.
- [ ] **Steg 5: Uppdatera raden om `hardware/coin-cell/`** i repots README: där finns nu även en kortlayout.
- [ ] **Steg 6: Kör alla tester, ERC och DRC igen.** Väntat: godkänt och 0 regelbrott.
- [ ] **Steg 7: Commit:** `Document manufacturing of the CR2477 board`

### Task 5: Före beställning (Patrik)

Kräver hårdvara och kan inte göras av en agent. Beställ inte kortet innan allt är avbockat.

- [ ] Skriv ut 1:1-PDF:en, mät konturen till 45 × 64 mm och lägg de riktiga delarna på utskriften.
- [ ] Välj en SMD-stiftlist till JP1 som passar fotavtrycket.
- [ ] Mät läckströmmen i C3 vid 3 V. Jämför med budgeten på 5–6 µA.
- [ ] Mät matningens variation på nRF54L15-DK med CR2477 och samma kondensatorer medan radion sänder. Databladets gräns är 10 mV.
- [ ] Prova Zigbee och strömförbrukning på nRF54L15-DK, även med koordinatorn avstängd.
