# Renske – reparasjon og opprydding

Renske er en Audio Unit / VST3-plugin for å reparere og rydde i opptak: klipping, klikk, knitring, munnlyder,
brumm, popp, lekkasje fra andre kilder, støy, publikumsstøy på live-vokal, romklang, pust og skarpe S-lyder. Den kan også endre balansen
mellom vokal, bass, perkusjon og resten i en ferdig miks. Alt ligger i én plugin som en fast **modulkjede**
der hver modul slås av og på for seg. En **assistent** lytter på lyden i 10 sekunder og foreslår hvilke
moduler som trengs, med innstillinger.

![Renske](docs/screenshot.png)

## Modulkjeden

Modulene kjøres i denne rekkefølgen (ovenfra og ned i vinduet). Klikk på navnet for å se kontrollene,
klikk på den runde knappen for å slå modulen av eller på. Til høyre i hver rad vises hvor mye modulen
jobber akkurat nå (reparasjoner per sekund, eller demping i dB).

### Tidsdomene

| Modul | Hva den gjør | Kontroller |
|---|---|---|
| **De-clip** | Tegner opp igjen bølgetopper som er kuttet av (digital klipping, overstyrt forforsterker). Korte klipp fylles med AR-interpolasjon, lange med en glatt kurve fra begge sider. | **Modus** (Auto finner klippenivået selv / Manuell), **Terskel** (bare Manuell), **Gain** (senker nivået etterpå så de gjenskapte toppene får plass) |
| **De-click** | Finner korte klikk og smell og fyller dem inn med lyd beregnet fra omgivelsene. Stemmebåndspulser i sang (som gjentar seg hver toneperiode) tas ikke for klikk. | **Følsomhet**, **Bredde** (hvor lange klikk som repareres) |
| **De-crackle** | Fjerner tett, svak knitring (vinyl, dårlige kabler). | **Mengde** |
| **Munnklikk** | Fjerner smatting, tungeklikk og spytt i tale og vokal (korte, lyse klikk). | **Følsomhet**, **Bredde** |
| **De-hum** | Fjerner brumm fra strømnettet og overtonene med smale notch-filtre. Hver overtone dempes bare så mye som det faktisk er brumm der, så rene opptak blir nesten ikke rørt. Brummen finnes med 0,1 Hz nøyaktighet og følges også i 50/60 Hz-modus (±0,5 Hz). | **Grunntone** (Auto følger brummen / 50 Hz / 60 Hz), **Overtoner** (1–16), **Q**, **Dybde** (største demping), **Diskant-slakk** (mindre demping av høye overtoner), **Lavkutt** |
| **De-plosive** | Demper popp fra P og B og vindstøt. Bare bassen under delefrekvensen dempes, og bare når den plutselig tar over. | **Følsomhet**, **Frekvens**, **Maks demping** |

### Spektraltrinn

Disse modulene deler én FFT-analyse og brukes likt på begge kanaler, så stereobildet beholdes.

| Modul | Hva den gjør | Kontroller |
|---|---|---|
| **De-bleed** | Fjerner lekkasje fra en annen kilde, f.eks. klikkspor eller monitorlyd i vokalmikrofonen. Krever **sidechain** (se under). | **Mengde**, **Maks demping** |
| **De-noise** | Fjerner sus, vifte- og romstøy. | **Kilde** (Adaptiv følger støyen selv / Lært profil), **Type** (Generell / Tale / Gitar), **Demping**, **Terskel**, **Glatting**, knappen **LÆR STØY** |
| **Publikum** | Fjerner publikumsstøy (jubel, applaus, prat, allsang) fra vokalspor og lar stemmen være i fred. Se egen del under. | **Mengde**, **Maks demping**, **Vokalvern**, **Slipp** |
| **Dialog-isolering** | Holder på stemmen og skrur ned alt annet. | **Separasjon**, **Bakgrunn** (hvor mye av bakgrunnen som blir igjen) |
| **De-reverb** | Demper romklang i opptaket. | **Mengde**, **Etterklang** (omtrent rommets RT60) |
| **Pustekontroll** | Finner innpust mellom fraser og senker dem. | **Følsomhet**, **Nivå** |
| **De-ess** | Demper skarpe S-, T- og SJ-lyder. | **Modus** (Spektral demper bare de skarpeste frekvensene / Klassisk demper hele området), **Terskel**, **Frekvens**, **Maks demping** |
| **Rebalanse** | Endrer nivået på vokal, bass, perkusjon og resten i en ferdig miks. Vokal finnes som det tonale i midten av stereobildet. | **Vokal**, **Bass**, **Perkusjon**, **Resten**, **Separasjon** |

### Utgang

| Kontroll | Hva den gjør |
|---|---|
| **Output** | Nivå ut etter hele kjeden. |
| **Mix** | Blander behandlet lyd med originalen. |
| **KUN FJERNET** | Lytt bare på det kjeden fjerner. Hører du stemme eller musikk her, er innstillingene for kraftige. |
| **LYTT** (i modulpanelet) | Lytt bare på det én modul fjerner, med modulen alene (også om den er av). Fint for å stille inn hver modul for seg. Slås av når vinduet lukkes. |
| **LAV FORSINKELSE** | For innspilling og live: forsinkelsen går ned fra ca. 107 ms til ca. 11 ms. Bare tidsmodulene virker (de-clip, de-click, de-crackle, munnklikk, de-hum, de-plosive); spektralmodulene står av og vises nedtonet. |
| **Spektrogram** | Viser lyden **INN**, **UT** eller bare det som er **FJERNET**. Dra over et område for å lære bort en lyd (se under). |

Dobbeltklikk på en knapp setter den tilbake til standardverdien. Vinduet kan skaleres fra hjørnet nede til høyre.

## Publikumsstøy på live-vokal

**Publikum** er laget for vokalmikrofoner fra konserter og opptredener, der publikum lekker inn. Målet er at
stemmen skal komme ut **uendret**, og at publikum forsvinner der det ikke skjules av stemmen.

Slik virker den:

- Den følger **tonehøyden** til stemmen (80 Hz – 1 kHz) og **beskytter overtonene**. Bare overtoner som står
  tydelig over publikum beskyttes, så tilfeldige topper i publikumsstøyen slipper ikke gjennom som «stemme».
- **Mellom overtonene** måles publikum i hver ramme, så applaus og rop under sangen tas med en gang.
- **Mellom frasene** dempes publikum helt ned til **Maks demping**.
- **S-, SJ-, F- og T-lyder** gjenkjennes på at de skifter spekteret mot diskanten. De skånes, også rett før en frase.
- **Pust og utklingning** i stemmen tas ikke: det publikum stemmen kan fjerne under sangen, er begrenset av hvor mye
  publikum som faktisk høres mellom frasene. Er det stille mellom frasene, røres ikke stemmen.
- Lyd som er klart **sterkere enn publikum** behandles som stemme selv om tonehøyden ikke finnes (sikkerhetsnett),
  så stemmen aldri porter vekk. Etter 2 sekunder uten tonehøyde regnes lyden som publikum (applaus etter en låt).
- Er sporet i **stereo** (f.eks. publikumsmikrofoner eller en stereobuss), regnes også ukorrelert lyd mellom
  venstre og høyre som publikum.

Kontroller:

| Kontroll | Hva den gjør |
|---|---|
| **Mengde** | Hvor mye av publikum som fjernes. Høyere tar mer, også rett under stemmen. |
| **Maks demping** | Den største dempingen (mellom frasene). 15–24 dB høres naturlig ut. |
| **Vokalvern** | Hvor godt stemmen skånes: overtoner, S-lyder, pust og utklingning. Høyere = tryggere for vokalen, litt mer publikum igjen. |
| **Slipp** | Hvor raskt dempingen kommer etter at stemmen stopper. Lengre gir mykere utklingning. |

Tips:

- Start med presetet **Live – Publikum** og lytt med **KUN FJERNET**. Hører du stemmen der, øk **Vokalvern**.
- Statuslinjen nederst viser tonehøyden som følges («Stemme funnet: 220 Hz»).
- **Dialog-isolering** fjerner mer bakgrunn, men endrer stemmen mer. Bruk **Publikum** når stemmen skal være uendret.
- Publikum er ikke laget for å fjerne et band eller andre instrumenter som lekker inn: bruk **De-bleed** med sidechain.

Målt på to ekte vokalspor (studioopptak, 40 s) med syntetisk publikum (jubel og applaus) lagt til, slik at
fasiten er kjent. Det finnes ingen ekte publikumsopptak i testene ennå.

| | Publikum | Dialog-isolering |
|---|---|---|
| Stemmen alene gjennom modulen (endring i sangen) | ca. −21 dB | – |
| Publikum dempet mellom frasene | ca. −20 dB | ca. −20 dB |
| Publikum dempet under sangen | −10 til −14 dB | −11 til −16 dB |
| Endring av stemmen, publikum like sterkt som stemmen | −6 til −7 dB | −7 til −11 dB |
| Samlet feil, publikum like sterkt som stemmen | 0 → −6,5 til −8 dB | 0 → −8 til −10 dB |

På ekte vokal er Publikum og Dialog-isolering altså omtrent like gode når publikum er sterkt. Dialog-isolering
fjerner litt mer, Publikum endrer stemmen litt mindre og skåner S-lyder bedre. Med svakt publikum, og når stemmen
ellers skal være mest mulig urørt, er Publikum det tryggeste valget. Prøv begge med **LYTT**.

## Assistenten

1. Trykk **ANALYSER** og spill av et typisk parti av sporet (analysen stopper selv etter 10 sekunder).
2. Assistenten ser etter klipping, klikk, knitring, munnlyder, brumm, popp, støy, publikum, romklang, pust og S-lyder
   og skriver hva den fant.
3. Trykk **BRUK FORSLAG**. Modulene den foreslår slås på med forslagene, resten slås av. Juster videre for hånd.

## Lær bort en lyd (marker i spektrogrammet)

Finn et sted i sporet der det **bare** er lyden du vil bli kvitt – før låta starter, mellom låtene, en pause med
vifte, sus, hvin, brumm eller publikum – og la Renske lære den bort fra hele sporet:

1. Spill av forbi stedet, så det vises i spektrogrammet (de siste ca. 5 sekundene vises; Renske husker ca. 11 s).
2. Stopp avspillingen. Bildet står da stille (Logic sender ikke lyd til pluginen når den står).
3. **Dra et rektangel** over området med bare den uønskede lyden. Bredden er tiden Renske lærer fra, høyden er
   frekvensområdet som skal tas bort – dra over hele høyden for alt, eller bare over et bånd (f.eks. et hvin
   rundt 3 kHz) for å la resten være i fred.
4. Trykk **LÆR BORT**. Avtrykket blir De-noise sin **lærte profil**, og De-noise slås på med **Kilde: Lært profil**.
   Lyden fjernes nå i hele sporet, også under musikken; frekvenser utenfor det markerte båndet røres ikke.
5. Flere ulike lyder? Marker neste og trykk **LEGG TIL** – profilene slås sammen. Øk **Demping** i De-noise
   for å ta mer. Profilen lagres i Logic-prosjektet.

Klikk i spektrogrammet (uten å dra) eller trykk **×** for å fjerne markeringen. Er markeringen eldre enn det Renske
husker, får du beskjed om å spille stedet på nytt. Med **LAV FORSINKELSE** på står De-noise av – slå den av først.
Det som læres er det gjennomsnittlige spekteret, så jevne lyder (sus, vifte, brumm, hvin) forsvinner best;
ujevne lyder som jubel og applaus dempes, men ikke helt – for publikum på vokal, bruk heller **Publikum**.

## Lære inn støy (De-noise)

1. Finn et parti med bare støy (før tellingen, mellom setninger).
2. Velg De-noise, trykk **LÆR STØY** mens partiet spilles, og trykk igjen (**STOPP**) etter 1–3 sekunder.
3. Kilde settes automatisk til **Lært profil**. Profilen lagres i Logic-prosjektet.

## De-bleed og sidechain i Logic Pro

1. Sett Renske på sporet med lekkasje (f.eks. vokalen) og slå på **De-bleed**.
2. Øverst i plugin-vinduet i Logic: velg sporet eller bussen som lekker inn (f.eks. klikksporet) i **Side Chain**-menyen.
3. Øk **Mengde** til lekkasjen forsvinner. Statuslinjen nederst i modulpanelet viser om sidechain-signalet mottas.

## Presets

Velg i menyen øverst (eller bla med `<` `>`). Fabrikk-presets vises også i Logics egen preset-meny.

**Tale:** Podkast-rens · Lett støyvask · Bråkete opptak · Mindre rom · Kirke og hall · Telefon og Zoom
**Vokal:** Munnlyder og pust · Popp og S · Klikkspor-lekkasje
**Live:** Publikum lett · Publikum · Mye publikum · Tale med applaus
**Gitar:** Forsterkersus og brumm · Akustisk rens
**Feil:** Brumm 50 Hz · Brumm 60 Hz · Klippet opptak · Digitale klikk
**Restaurering:** Vinyl – Lett · Vinyl – Gammel og slitt · Kassett – Sus
**Rebalanse:** Vokal ned (karaoke) · Bare vokal · Trommer ned · Vokal litt fram

Egne presets lagres med **LAGRE** i `~/Library/Audio/Presets/SB Audio/Renske/`.

## Bygge på Mac

Fra rotmappen (`SBAudio/`):

```bash
scripts/build.sh Renske
```

## Teknisk

- **Forsinkelse:** fast ~107 ms ved 44,1/48 kHz (2048 samples i klikktrinnet + 3072 i spektraltrinnet), uansett
  hvilke moduler som er på, så Logic kompenserer uten å måtte endre noe underveis. Med **LAV FORSINKELSE** 512
  samples (~11 ms): klikktrinnet kjører med et kort vindu (3 × 256) og spektraltrinnet står av. Bytte mellom
  modusene (og LYTT) tones ut og inn over 10 ms. Mono og stereo, valgfri sidechain.
- **De-clip / De-click / De-crackle / Munnklikk:** vinduer på 3 × 1024 samples. LPC (orden 24) med Levinson,
  deteksjon på prediksjonsfeilen mot en robust (median-basert) skala, reparasjon med minste kvadraters
  AR-interpolasjon (LSAR, båndet Cholesky). Klipp: AR-modell estimert bare fra uklippede samples, lange klipp
  fylles med kubisk tilpasning til begge sider, aldri innenfor klippnivået. Periodisitetssjekk: perioden finnes
  fra bølgeformen (desimert autokorrelasjon); et treff med like sterke pulser én periode før og etter er en
  stemmebåndspuls og repareres ikke.
- **De-hum:** smale notch-filtre (signalet minus et smalt båndpass, dobbel presisjon) på grunntonen og overtonene,
  samme bredde i Hz på alle. Grunntonen finnes med Goertzel-skann (2 s vindu, 48–52 og 58–62 Hz i 0,1 Hz steg)
  der kontrasten mot nivået mellom overtonene snittes over ~5 s (brumm står stille, en stemme beveger seg), og
  toppen interpoleres. Dybden per overtone følger hvor tydelig brummen er der (3 dB: ingen, 12 dB: full).
- **De-plosive:** komplementær deling ved delefrekvensen, rask demping av bassbåndet når det dominerer resten.
- **Spektraltrinn:** STFT 2048 (4096/8192 ved høyere samplerate), 75 % overlapp, sqrt-Hann, to rammer framoverblikk.
  Støygulv med minimumsstatistikk (glidende minimum over ~2 s, 25-persentil per 1/6 oktav så holdte toner ikke
  regnes som støy), biasfaktor 2 (justert på ekte vokal). De-noise: spektral subtraksjon med glatting i tid og frekvens. De-reverb: modell for sen
  etterklang (Lebart). Rebalanse: harmonisk/perkusiv separasjon med median-filtre + senter-ekstraksjon fra L/R.
- **Publikum:** tonehøyde per ramme med harmonisk prominens-summering (80 Hz – 1 kHz, 1/48 oktav, kontrast mot median
  av kandidatene, kontinuitet), maske på overtoner med SNR over publikum, publikum målt i dalene mellom overtonene
  (fratrukket vinduets lekkasje) og begrenset av nivået mellom frasene, samt 3 × langtids-minimumet av signalet
  (fanger et publikum som ligger der hele tiden), Wiener-forsterkning med gulv, port mellom frasene,
  S-lyd-gjenkjenning på spektral tilt, nivåbasert stemmeaktivitet med to rammer framoverblikk, og koherens mellom
  L/R i stereo. Assistenten regner det som publikum når bakgrunnen holder seg i pauser lenger enn 0,4 s og
  svinger i nivå (jubel, applaus), ikke jevn sus eller romklang som dør ut. Ca. 0,7 % CPU ekstra (48 kHz).
- **Tester:** `tests/RenskeTests.cpp` – 54 kontroller av hver modul på syntetisk lyd med kjent fasit, falske treff,
  parameter-ID-er, oppsett (mono/stereo, 44,1–192 kHz, blokker 1–4096), presets, tilstand, lav forsinkelse og
  LYTT. Bygges og kjøres av `scripts/build.sh Renske`; bygget stopper hvis en kontroll feiler. Med egne opptak:
  `build/plugins/Renske/tests/RenskeTests_artefacts/Release/RenskeTests ekte <vokal.wav> [andre spor fra samme låt]`.
- Kilde: `Source/RepairDsp.h` (all DSP), `Source/Modules.h` (parameter-ID-er og modulliste),
  `Source/PluginProcessor.*` (parametere, kjede, assistent, tilstand), `Source/PluginEditor.*` (GUI),
  `Source/FactoryPresets.h`.

### Begrensninger

Renske bruker klassisk signalbehandling, ikke trente nevrale nett. Dialog-isolering, Rebalanse og De-bleed fungerer
best når kilden er tydelig skilt fra resten (nivå, stereoplassering, tonalitet), og blir ikke like rene som
verktøy basert på maskinlæring. Målt på en ekte miks (låten satt sammen igjen fra stemmene) flytter **Rebalanse**
vokalen bare ca. 3 dB når den bes om 12–24 dB, fordi vokal og trommer begge ligger i midten. **De-clip** hjelper
på lett klipping, men gjenskaper ikke kraftig klippede vokaltopper. Renske er en effekt-plugin i sanntid – det finnes ingen egen lydeditor med
spektral redigering (markere og male bort lyder i spektrogrammet).

iZotope og RX er varemerker for sine eiere. Renske er en egen konstruksjon og ikke en kopi av noe annet produkt.

JUCE er lisensiert under AGPLv3 / JUCE-lisens (gratis for personlig bruk under omsetningsgrensen).
