# Delta – nevral stem splitter

Delta er en Audio Unit / VST3-plugin som skiller en ferdig miks i **vokal, trommer, bass, gitar, piano og resten**
– rett i Logic Pro, uten nett og uten abonnement. Skillingen gjøres av et nevralt nettverk, **BS-RoFormer SW**
(band-split transformer, samme modell som MVSEP og Ultimate Vocal Remover bruker for seks stemmer), som kjører på
Mac-ens GPU via Core ML. På macOS 13–14 brukes den eldre Demucs-modellen (`htdemucs_6s`).

Rundt modellen er Delta bygget av det beste fra de kjente verktøyene:

| Hentet fra | I Delta |
|---|---|
| **Logic Pro** (Stem Splitter) | Ett klikk, seks stemmer, alt skjer i prosjektet. Stemmene spilles av på samme sted i tidslinjen som originalen. |
| **Ultimate Vocal Remover** / **MVSEP** | Den samme RoFormer-modellen for seks stemmer, med valgbar overlapp mellom segmentene. Skiller særlig gitar og bass mye bedre enn Demucs (også akustisk gitar mot akustisk bass), og lar instrumenter som ikke spiller være stille. |
| **SpectralLayers Pro** | Spektral forfining («unmix»): stemmene til sammen blir nøyaktig originalen (Myk), eller mikset fordeles på nytt etter stemmenes spektrum så blødning dempes (Sterk). Spektrumvisning per stemme. Lead/kor-deling av vokalen. |
| **Moises** | Mikser med nivå, pan, mute og solo per stemme, øve-presets (karaoke, uten bass …), loop, tempo- og toneart-gjenkjenning, eksport av stemmer og miks. |

![Delta](docs/screenshot.png)

## Slik bruker du den

1. Sett **Delta** som insert på sporet med miksen (*Audio Units → SLOWHAND → Delta*).
2. Delta står straks klar til opptak (● i statuslinjen). Trykk **play** i Logic og spill gjennom sporet – eller
   bare delen du vil skille. Delta tar opp det som spilles, med posisjonen i tidslinjen (som Melodyne).
3. Stopp avspillingen – eller la den gå forbi slutten av regionen. Delta skiller **mens du spiller** (modellen er
   raskere enn sanntid; statuslinjen viser «Skilt underveis»), så når du stopper, gjenstår bare de siste segmentene:
   stemmene er klare rundt 20–25 sekunder etter stopp, uansett hvor lang låta er (på **Rask**, M1 Pro). Første gang
   brukes noen sekunder ekstra på å forberede modellen. Stopper du før 2 sekunder, fortsetter opptaket bare neste gang du trykker
   play. Opptaket får navnet på sporet i Logic (f.eks. «Akustisk gitar 29.11 13.01»).
4. Spill av i Logic: Delta erstatter sporets lyd med stemmene, sample-nøyaktig på samme sted. Utenfor det som er
   tatt opp slippes sporet gjennom som før.

**Raskere enn sanntid – offline bounce:** i stedet for å trykke play, velg *File › Bounce › Project or Section …*
med **Mode: Offline** (ta gjerne bort «Add to Apple Music Library»). Logic sender da hele sporet gjennom Delta på noen få
sekunder (en låt på 53 s: under 2 s), og Delta skiller etterpå. Opptaket blir nøyaktig det samme som ved avspilling
(målt 101 dB mot originalfilen – Delta venter heller enn å miste blokker). Bounce-fila trenger du ikke. Lønner seg mest
for lange låter: avspillingen sparer du helt, men skillingen kan ikke gå samtidig.

Et lagret prosjekt som allerede har stemmer, starter ikke nytt opptak. Vil du ta opp på nytt, trykk **● FANG OPP**.

**Med ARA** (verter som kjører pluginen i sin egen prosess: klassisk Logic Pro, Cubase, Studio One, Reaper …):
Delta henter regionene på sporet direkte, uten avspilling, og skiller dem automatisk. Flytter eller trimmer du
regionene, spilles originalen med en gang, og stemmene lages på nytt. I Logic må Delta da stå i første insert-plass.
**Logic Pro Creator Studio** kjører alle tredjeparts-plugins i en egen prosess (`AUHostingService`), og der fungerer ARA
bare for AUv3-plugins (ARA SDK 2.3), noe JUCE ikke støtter ennå – der brukes det automatiske opptaket over.

Du kan også **slippe en lydfil** (WAV, AIFF, FLAC, MP3, M4A) rett på vinduet, eller trykke **ÅPNE FIL …**, og så **SKILL**.
En fil legges fra start av prosjektet.

## Kontroller

| Kontroll | Hva den gjør |
|---|---|
| **SKILL / SKILL PÅ NYTT** | Skiller opptaket eller filen. Når stemmene er laget: skiller det samme opptaket på nytt (f.eks. etter å ha endret kvalitet, eller for å få stemmer laget med Demucs med den nye modellen) – uten å spille inn igjen. Med ARA: skiller sporet på nytt. Den gamle analysen beholdes til du sletter den i **…**-menyen. |
| **FANG OPP** | Bare uten ARA: tar opp fra sporet mens Logic spiller. Står klart av seg selv når Delta settes inn uten stemmer; trykk **AVBRYT OPPTAK** for å slå det av. Avspillingen stoppes → opptaket skilles. Trykk igjen (**STOPP OG SKILL**) for å skille uten å stoppe Logic. |
| **ÅPNE FIL …** | Bare uten ARA: åpner en lydfil i stedet for opptak. |
| **Kvalitet** | Hvor mange segmenter som overlapper hvert punkt (flere snitt gir jevnere overganger): **Rask** 2 (standard – det modellen er laget for), **Høy** 3 (ca. 1,5× tid, litt jevnere), **Maks** 6 (ca. 3× tid). Med Demucs (macOS 13–14): overlapp og forskjøvne pass som før (25 % / 50 % + 2 pass / 75 % + 4 pass). Gjelder neste skilling. |
| **SKILL** / **AVBRYT** | Starter skillingen / avbryter jobben som pågår. |
| **Instrumenter** | Velg hvilke instrumenter som er med i låta (Vokal, Trommer, Bass, Gitar, Piano, Resten). Det modellen ellers ville lagt i instrumenter som er slått av, fordeles på de valgte etter hvem som eier hver frekvens – alt havner i sporene du har definert, og bare de vises. Velg før du skiller, eller endre etterpå (bare ny etterbehandling, noen sekunder). Tempo finnes fra alle sporene når trommer er slått av. |
| **Forfining** | **Av**: rå modellutgang. **Myk** (standard): beholder lyden og fasen fra modellen og fordeler bare det som mangler, så stemmene summerer nøyaktig til originalen. **Sterk**: maskerer originalen – kutter mer lekkasje, men kan gi «undervannslyd», særlig på gitar under vokal. Endres uten ny skilling (tar noen sekunder). |
| **Del vokal i lead og kor** | Deler vokalen i en sentrert **lead** og et **kor** (det som ligger bredt i stereobildet). Slideren ved siden av bestemmer hvor strengt «midten» tolkes. Fungerer best når koret er panorert ut. |
| **M / S** | Mute og solo per stemme. |
| **Nivå** | −∞ til +12 dB per stemme. Dobbeltklikk = 0 dB. |
| **Pan** | Balanse per stemme. Dobbeltklikk = midten. |
| **↗ (dra ut)** | Dra stemmen rett inn i Logic (lager et nytt spor). Fra opptak: legg regionen der opptaket startet (vises øverst til høyre). |
| **Spor** | Klikk for å flytte avspillingen, dra for å velge et loop-område. Fargestripen til venstre er nivåmeter. |
| **▶ / LOOP** | Spill av i Delta når Logic står stille (sporet må være valgt i Logic, så Logic prosesserer det). |
| **BØLGE / SPEKTRUM** | Bølgeform eller spektrogram (30 Hz–16 kHz, logaritmisk) per stemme. |
| **STEMMER / ORIGINAL** | A/B: hør originalsporet uten Delta. |
| **↗ SPOR I LOGIC** | Legger stemmene ut på egne spor i Logic. Klikk: Delta lager én fil per stemme som starter ved takt 1 (med stillhet frem til der opptaket begynte). Knappen blir **↗ DRA TIL TAKT 1**: dra den inn på tidslinjen i Logic, slipp nøyaktig på takt 1 og velg «Create new tracks» – hver stemme får sitt eget spor, sample-nøyaktig der originalen ligger. Logic legger regionene der du slipper (festet til rutenettet): starter de ikke på 1 1 1 1, la dem være markert og velg *Edit › Move › To Recorded Position* – filene har tidsstempel (BWF) for prosjektstart 01:00:00:00. Når du har sluppet, dempes originalsporet (**DEMP SPORET**); slipper du tilbake i Delta-vinduet, skjer ingenting. Bare stemmer med lyd tas med. |
| **DEMP SPORET** | Gjør sporet Delta står på stille – originalen er dempet mens stemmene spilles fra egne spor. Delta tar fortsatt opp fra sporet. Lagres med prosjektet. Trykk igjen for å høre sporet. |
| **EKSPORTER …** | Lagrer stemmene som WAV (32-bit float, så ingenting klipper) og eventuelt miksen slik mikseren står. |
| **UT** | Utnivå for hele Delta. |
| **Tempo / Toneart** | Anslag fra trommestemmen (onset-autokorrelasjon) og de harmoniske stemmene (kroma + Krumhansl-profiler). Toneart er et anslag – sjekk med øret. |
| **…** | Vis stemmefilene i Finder, fjern stemmene fra pluginen, slett gamle analyser. |

## Presets

Presetene lagrer mikseren (ikke selve stemmene): Alle stemmer · Karaoke (uten vokal) · Karaoke med kor · A cappella ·
Vokal fremme · Uten trommer · Bare trommer · Bare rytmeseksjon · Øv på bass/gitar/piano (uten instrumentet) ·
Øv på trommer (trommer lavt) · Instrumental uten trommer. Egne presets lagres i
`~/Library/Audio/Presets/SB Audio/Delta/`. Mikseren kan også automatiseres i Logic.

## Hvor stemmene lagres

Stemmene for hvert prosjekt ligger i `~/Library/Application Support/SLOWHAND/Delta/Sessions/<id>/`
(kilde og rå modellutgang som FLAC, ferdige stemmer som WAV). Logic-prosjektet husker hvilken analyse det bruker,
så stemmene er der når prosjektet åpnes igjen. En låt på 4 minutter bruker rundt 0,7 GB. Slett gamle analyser
fra **…**-menyen (prosjekter som bruker dem må da skilles på nytt). Stemmer som er dratt inn i Logic peker på disse
filene – kopier dem inn i prosjektet (*File → Project Management → Consolidate*) eller bruk **EKSPORTER** hvis du vil
rydde senere.

## Begrensninger

- Krever **macOS 13** eller nyere. BS-RoFormer-modellen krever **macOS 15**; på 13–14 brukes Demucs (dårligere på gitar,
  bass og piano). Raskest på Apple Silicon.
- Stemmer som er laget med Demucs før oppdateringen, beholdes. Trykk **SKILL PÅ NYTT** for å lage dem på nytt med den
  nye modellen fra det samme opptaket.
- Opptil 20 minutter per skilling.
- Gitar og piano er de vanskeligste stemmene; det som ikke passer noe sted havner i **Resten**.
- Lead/kor-delingen bruker stereobildet, ikke en egen modell: dobbel lead i midten havner i lead.
- Logic slutter å kalle pluginen når regionene på sporet er slutt, så Delta tolker 1,5 sekunder uten lyd fra Logic under
  avspilling som stopp. Har sporet flere regioner med lange hull mellom, kan opptaket derfor skilles ved det første hullet
  – spill da gjennom ett område om gangen, eller trykk **● FANG OPP** og spill videre.
- **Spor i Logic** forutsetter at prosjektet starter på takt 1 (01:00:00:00), som er standard.

## Bygge på Mac

Fra rotmappen (`SBAudio/`):

```bash
scripts/build.sh Delta
```

Første bygg lager Core ML-modellene (`plugins/Delta/tools/prepare.sh`): et Python-miljø i `build/stemmodel/venv`
med PyTorch, coremltools og Demucs. Skriptet laster ned BS-RoFormer-sjekkpunktet (700 MB, kontrollert med SHA-256) og
Demucs-vektene og konverterer til `build/stemmodel/out/DeltaRoformer.mlpackage` (~335 MB) og `Delta6s.mlpackage`
(~74 MB). Begge legges inn i plugin-bunten. Det tar noen minutter og trenger nett; senere bygg gjenbruker modellene.

## Teknisk

- **Modell**: BS-RoFormer SW (band-split RoPE-transformer, 12 lag, 6 stemmer). Bare maskenettverket er konvertert til
  Core ML (fp16, macOS 15, kjører på GPU, ca. 2,9 s per segment på 13,4 s på M1 Pro). STFT (2048/512), kompleks
  maskering og iSTFT er skrevet i C++ (`Source/RoformerDsp.h`), likt `torch.stft` (137 dB). Maskene fra Core ML avviker
  41–63 dB fra PyTorch. Segmentering som `demix()` i Music-Source-Separation-Training: 13,4 s segmenter, lineære
  overganger over en tidel av segmentet, refleksjon i endene.
- **Reserve (macOS 13–14)**: HTDemucs 6s (hybrid transformer: tids- og spektrogramgren), fp16 på GPU, STFT/iSTFT i C++
  (`Source/StemDsp.h`, 136 dB mot PyTorch). Segmentering som `demucs.apply.apply_model`: 7,8 s segmenter med
  triangulære overganger, normalisering som `separate.py`, shifts med jevnt fordelte forskyvninger opptil 0,5 s.
- **Resampling**: egen Kaiser-vindusbasert sinc (±32 nullgjennomganger, anti-alias), ~100 dB ren.
- **Skilling under opptak** (BS-RoFormer): en egen tråd resampler opptaket etter hvert som det kommer, og kjører
  modellen på hvert segment som er helt tatt opp (`extendMaskedPrefix` i `RoformerDsp.h`). Når Logic stopper, gjenbruker
  `separateMasked` disse segmentene – bare hvis inngangen til hvert av dem er bit for bit den samme i det ferdige opptaket
  (64-bits hash), ellers skilles alt på nytt. Resultatet er identisk med å skille alt etterpå. Kildefilen skrives
  samtidig med modellen. Målt på et opptak på 53 s: 47 s → 23 s fra stopp til ferdig; resten er fast (de 3–4 siste
  segmentene, lagring og forfining), så en låt på 4 minutter går fra rundt 3 minutter til rundt 25 sekunder.
- **Forfining**: strømmende STFT (4096/1024, sqrt-Hann), vekter wᵢ = Pᵢ / ΣP. Myk: Yᵢ = Xᵢ + wᵢ · (miks − ΣX).
  Sterk: masker Pᵢ² / ΣP² brukt på originalens spektrum. Målt på vokal + akustisk gitar med fasit (RoFormer): gitar
  21,0 dB SDR med Myk mot 14,3 med Sterk, vokal 25,2 mot 18,5. Lead/kor: Avendano/Jot-senteruttrekk.
- **ARA 2** (`Source/AraSupport.h`): regionene på sporet leses med `ARAAudioSourceReader` på en bakgrunnstråd og
  legges ut på tidslinjen (`renderTimeline`, med resampling hvis lydfilen har annen samplingsfrekvens). Et
  fingeravtrykk av regionene (kilde, posisjon, lengde) knyttes til analysen, og en tellerverdi for hver redigering
  av ARA-dokumentet gjør at lydtråden aldri spiller stemmer som ikke passer til regionene. Originalen spilles via
  en bufret leser (`BufferingAudioReader`), slik JUCEs ARA-eksempel gjør. ARA SDK 2.2.0 hentes av CMake.
- **Avspilling**: stemmene leses fra minnemappede WAV-filer i lydtråden (ingen allokering, ingen låser), myke
  overganger på nivå/mute/solo. Null latens.
- Kilde: `Source/RoformerDsp.h` og `Source/StemDsp.h` (DSP), `Source/CoreMLNetwork.mm` (Core ML), `Source/Session.h` (filer),
  `Source/PluginProcessor.*` (opptak, jobber, avspilling), `Source/PluginEditor.*` (GUI),
  `tools/convert_roformer.py` og `tools/convert_model.py` (PyTorch → Core ML), `tests/DeltaTests.cpp` og `tests/DeltaAraTests.cpp`
  (en minimal ARA-vert som laster den bygde `Delta.vst3`: henting, automatisk skilling, plassering i tidslinjen,
  flytting av region – 10 kontroller). Begge kjøres av `build.sh`.
  `DeltaTests fil <lydfil>` skiller en fil fra kommandolinjen (`DELTA_MODEL=demucs` for den gamle modellen,
  `DELTA_OVERLAPS=<n>` for overlapp).

BS-RoFormer-arkitekturen (`tools/bsr/`) er fra ZFTurbo/Music-Source-Separation-Training (MIT-lisens). **Lisensen for
BS-RoFormer SW-vektene er ukjent:** de ble lagt ut på Hugging Face av en bruker som ikke finnes lenger, og ingen kilde
oppgir en lisens. Delta bruker dem til eget bruk; avklar lisensen før Delta selges eller deles videre.
Demucs er utviklet av Meta AI og utgitt under MIT-lisens (github.com/facebookresearch/demucs). Logic Pro,
Ultimate Vocal Remover, SpectralLayers, MVSEP og Moises er varemerker for sine respektive eiere; Delta er en egen
konstruksjon og bruker ingen kode eller modeller fra disse produktene utover Demucs.

JUCE er lisensiert under AGPLv3 / JUCE-lisens (gratis for personlig bruk under omsetningsgrensen).
