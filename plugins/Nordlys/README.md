# Nordlys – atmosfærisk synth

Nordlys er en Audio Unit / VST3-**synth** (instrument) for Logic Pro, inspirert av måten store «atmosfære-synther»
som Spectrasonics Omnisphere er bygget opp: flere lag som spilles samtidig, granulær syntese, en XY-kule som former
lyden mens du spiller, en fleksibel modulasjonsmatrise, arpeggiator og innebygde effekter.
Alle lyder lages i sanntid – det følger ikke med noe sample-bibliotek, så pluginen er liten og laster raskt.

![Nordlys](docs/screenshot.png)

## Oppbygging

```
 Tone inn ─▶ Arpeggiator ─▶ 16 stemmer × 4 lag (A–D) ─▶ Effektrack (4 plasser) ─▶ Chorus ─▶ Delay ─▶ Reverb ─▶ Master
                                │
            Lag: Oscillator ─▶ Drive ─▶ Filter ─▶ Amp-envelope ─▶ Nivå / Pan
                 (+ filter-envelope og to LFO-er per lag)
```

### Lag A–D

Hvert lag er en komplett synth. Slå lag av/på med **A B C D** til venstre; skyveren ved siden av er lagets nivå.
Velg fanen **LAG A … LAG D** for å redigere laget.

| Del | Kontroller |
|---|---|
| **Oscillator** | **Analog** (sinus → trekant → sag → firkant), **Wavetable** (morfer gjennom en bølgebank), **FM** (to operatorer), **Granular** (mange små korn hentet fra bølgebanken) og **Noise** (farget støy). |
| **Bølgebank** | Analog, Glass, Choir (vokaler a–o–u–e–i), Strings, Organ, Digital, Air, Metal. Brukes av Wavetable og Granular. |
| **Form / Posisjon** | Analog: bølgeform. Wavetable/Granular: posisjon i banken. FM: modulasjonsmengde. Noise: farge. |
| **Symmetri / Ratio** | Bøyer bølgeformen (50 % = uendret). I FM-modus: frekvensforholdet mellom operatorene (0,5:1 – 8:1). |
| **Unison / Detune / Bredde** | Opptil 7 stemmer per tone, stemt fra hverandre og spredt i stereo. |
| **Granular** | **Størrelse** (kornlengde), **Tetthet** (antall overlappende korn), **Spredning** (hvor i banken kornene hentes), **Pitch** (tilfeldig tonehøyde per korn) og **Shimmer** (andel korn en oktav/kvint over – gir glitrende tekstur). |
| **Stemming / miks** | Oktav, halvtone, fin, nivå og panorering. |
| **Filter** | Low Pass 24/12, Band Pass, High Pass, Notch eller Off. Cutoff, resonans, envelope-mengde (±), key tracking og drive. |
| **Envelopes** | Egen ADSR for filter og amp. |
| **LFO 1 / LFO 2** | Sine, Triangle, Saw, Square, S&H og Drift (myk tilfeldig bevegelse). **Fade** gir forsinket LFO, f.eks. vibrato som kommer inn etter tonen. LFO-ene kobles til mål i modulasjonsmatrisen. |

### Orb

Den glødende kula øverst til venstre er en XY-kontroll med to modulasjonskilder: **Orb X** og **Orb Y**.
Dra punktet for å endre lyden mens du spiller (Logic kan automatisere begge). Med **Fart** og **Radius** sirkler
Orb automatisk rundt punktet, så lyden beveger seg av seg selv. Dobbeltklikk setter punktet i midten.
Hva Orb gjør bestemmes i modulasjonsmatrisen – fabrikk-presetene har allerede koblet den til noe som høres.

### Modulasjon

Åtte spor: **Kilde × Via × Mengde → Mål**, for alle lag eller ett bestemt lag.

- **Kilder:** LFO 1, LFO 2, Filter Env, Amp Env, Mod Wheel, Velocity, Aftertouch, Key, Random, Orb X, Orb Y.
- **Via:** skalerer mengden med en annen kilde – f.eks. *LFO 1 → Fine via Mod Wheel* = vibrato bare når modhjulet er oppe.
- **Mål:** Pitch, Fine, Cutoff, Resonance, Level, Pan, Shape, Symmetry, Grain Size, Grain Density, Detune, LFO 1/2 Rate.

### Arp · FX

| Del | Kontroller |
|---|---|
| **Arpeggiator** | Up, Down, Up/Down, Random, As Played og Chord. Rate 1/1–1/32 (med trioler), 1–4 oktaver og gate. Følger Logics tempo og takt. Sustain-pedalen holder akkorden. |
| **Chorus** | Mix, rate, dybde. |
| **Delay** | Ping-pong, tempo-synket (1/32 – 1/2, prikket og triol), feedback og tone. |
| **Reverb** | Samme reverb-motor som Aura: Ambience, Room, Chamber, Hall, Plate, Vintage. Mix, decay og tone. |
| **Spillemåte** | **Poly** (16 stemmer), **Mono** eller **Legato**, glide (portamento), pitch bend-område og velocity-følsomhet. |

### Effekter

Fanen **EFFEKTER** er en effektrack med fire plasser som lyden går gjennom i rekkefølge (1 → 4). Velg effekt i menyen på
hver plass – knappene får da sensible standardverdier for den effekten. Knappen med nummeret slår plassen av/på (bypass),
og **▲ ▼** flytter effekten i kjeden. Hver plass har fire knapper som skifter betydning etter effekten, og **MIX**
(blanding av ren og behandlet lyd).

| Effekt | Knapper | Bruk |
|---|---|---|
| **Drive** | Drive, Tone, Karakter, Ut | Metning fra varm rør-aktig til hard og skjev (2× oversampling). |
| **Bitcrusher** | Bits, Rate, Glatting, Ut | Lo-fi: færre bits og lavere samplingsfrekvens. |
| **Filter** | Cutoff, Resonans, LFO-fart, LFO-dybde | Low pass 24 dB med egen LFO – filtersveip på hele lyden. |
| **Phaser** | Fart, Dybde, Feedback, Frekvens | Svevende, vandrende hakk. |
| **Flanger** | Fart, Dybde, Feedback (±), Forsinkelse | Jetfly-sveip; negativ feedback gir hulere klang. |
| **Chorus** | Fart, Dybde, Forsinkelse, Feedback | Bredde og bevegelse. |
| **Tremolo** | Fart, Dybde, Form, Stereo | Volumbølge – fra myk sinus til hard hakking; Stereo gjør det til auto-pan. |
| **Echo** | Tid (synket til tempo), Feedback, Tone, Wobble | Tape-ekko: hvert ekko blir mørkere, og høy feedback metter i stedet for å løpe løpsk. |
| **Reverb** | Type, Decay, Tone, Predelay | Samme motor som Aura (Ambience, Room, Chamber, Hall, Plate, Vintage). |
| **Compressor** | Terskel, Ratio, Angrep, Gain | Jevner ut og gir trøkk. Lav mix = parallellkompresjon. |
| **EQ** | Bass, Mellom, Frekvens, Diskant | Bass-shelf 120 Hz, mellomtone 150 Hz–6 kHz, diskant-shelf 6 kHz (±15 dB). |
| **Stereo Width** | Bredde, Mono bass | 0–200 % stereobredde; Mono bass holder bassen i midten. |

**Plassering** (øverst til høyre på fanen) bestemmer om racket ligger *før* (standard) eller *etter* chorus, delay og
reverb på ARP · FX-siden. «Etter» lar f.eks. drive eller bitcrusher behandle romklangen også.
Alle knappene kan automatiseres i Logic (*FX 1 Param 1* osv. – verdien vises i riktig enhet for effekten som er valgt).

Dobbeltklikk på en knapp setter den tilbake til standardverdien; dobbeltklikk på en verdi for å skrive inn et tall.
Vinduet kan skaleres fra hjørnet nede til høyre. Klaviaturet nederst kan spilles med musa.

## Presets

Velg i menyen øverst (eller bla med `<` `>`). Menyen er delt i undermenyer etter kategori.
**Søk:** trykk forstørrelsesglasset (eller *Søk …* i menyen) og skriv deler av navnet eller kategorien, f.eks.
«piano» eller «pad varm». Piltastene flytter, klikk prøver en preset uten å lukke søket, og dobbeltklikk eller Enter
velger og lukker.
Fabrikk-presetene vises også i Logics egen preset-meny. Totalt 115 presets:

| Kategori | Presets |
|---|---|
| **Pad** (21) | Nordlys · Varm analog · Glassmorgen · Kor i katedral · Dyp drone · Vinterlys · Polarnatt · Sølvstrenger · Myk 80-talls · Pulserende · Fjellvann · Bølgende hav · Glødende kor · Lys og luft · Tidevann · Varm ballade · Phaser-sveip · Tape-drøm · Frossen hall · Flanger-himmel · Pulserende gate |
| **Tekstur** (12) | Granulær vind · Skimrende stjerner · Digitalt hav · Isflak · Regn på taket · Maskinrom · Hvisken · Krystallgrotte · Fjern radio · Stjernestøv · Puls i mørket · Granulær hall |
| **Atmosfære** (7) | Fjern tone · Nordlysdans · Dyp skog · Kosmisk drone · Sakral · Uro · Morgendis |
| **Keys** (15) | Elektrisk piano · Glassklokker · Orgel · Vintage EP · Myk klokke-EP · Celesta · Vibrafon · Kirkeorgel · Rock-orgel · 80-talls FM-piano · Rhodes-stil · Pianopad · Lo-fi EP · Fase-piano · Skitten orgel |
| **Strings** (4) | Ensemble · Langsomme · Pizzicato · Høye fioliner |
| **Brass** (3) | Synth-brass · Myke horn · Stab |
| **Synth** (5) | Supersaw · Akkord-stab · Retro-poly · Filter-puls · Knust stab |
| **Pluck** (6) | Harpe i tåke · Glass-pluck · Kalimba · Marimba · Analog pluck · Digital klokke |
| **Bass** (12) | Sub og knurr · Wobble · Fet analog · Sub sinus · FM-bass · Pluck-bass · Reese · Acid · Mørk drone-bass · Komprimert drive · Knurr · Lo-fi sub |
| **Lead** (12) | Nordlys-lead · Synkron kvadrat · Myk sinus · Skrikende sag · Fløyteaktig · Glide-lead · Chiptune · Kor-lead · Sekkepipe · Fuzz-ekko · Bitknas · Synthwave |
| **Arp** (11) | Krystallpuls · Analog sekvens · Glassregn · Akkordpuls · Trioler i tåke · Rask sekvens · Klokkespill · Mørk bass-sekvens · Drømmende · Ekko-kaskade · Filtersveip |
| **FX** (6) | Oppsveip · Romvind · Laser · Sirene · Radiostøy · Uendelig ekko |

**Keys – 80-talls FM-piano** er laget i ånden til det klassiske FM-el-pianoet fra 80-tallet: hardt anslag gir et lyst,
metallisk «tine»-angrep som raskt blir til en rund tone. Modhjulet gir auto-pan-tremolo.

**Keys – Rhodes-stil** er et tine-el-piano: spilt mykt er det rundt og varmt, hardt anslag gir den kjente «barken».
Modhjulet gir stereo-tremolo som på et suitcase-piano, og Orb X gir mer bark.

**Lead – Sekkepipe** har to bordun-lag (A3 og A2) som ligger fast på A uansett hvilken tone du spiller – spill melodien
i A-mixolydisk (G-dur-skala med A som grunntone) for ekte sekkepipe-klang. Orb X skrur tenor-borduren ned.

Disse presetene bruker effektracket (fanen EFFEKTER) – fine utgangspunkt for å se hva effektene gjør:

| Preset | Effekter |
|---|---|
| Pad – Phaser-sveip | Phaser → Stereo Width |
| Pad – Tape-drøm | Chorus → Echo med mye wobble |
| Pad – Frossen hall | Lang Reverb i racket → Stereo Width |
| Pad – Flanger-himmel | Langsom Flanger |
| Pad – Pulserende gate | Firkant-Tremolo som rytmisk gate → Echo |
| Tekstur – Granulær hall | Phaser → Vintage-Reverb |
| Keys – Lo-fi EP | Bitcrusher → Tremolo → EQ |
| Keys – Fase-piano | Phaser → Auto-pan (Tremolo med Stereo) |
| Keys – Skitten orgel | Drive → rask Chorus → EQ |
| Synth – Filter-puls | Filter med LFO → Chorus → Echo |
| Synth – Knust stab | Drive → Bitcrusher → Compressor |
| Bass – Komprimert drive | Compressor → Drive → EQ |
| Bass – Knurr | Filter med LFO → Drive → Compressor |
| Bass – Lo-fi sub | Bitcrusher → EQ |
| Lead – Fuzz-ekko | Drive → Echo |
| Lead – Bitknas | Bitcrusher → Echo |
| Lead – Synthwave | Chorus → Echo → Plate-Reverb |
| Arp – Ekko-kaskade | Triol-Echo → Stereo Width |
| Arp – Filtersveip | Resonant Filter med LFO → Echo |
| FX – Radiostøy | Filter med LFO → Bitcrusher |
| FX – Uendelig ekko | Echo med nesten full feedback → Reverb |

Prøv **modhjulet** og **Orb** på alle presetene – de fleste er koblet til noe (f.eks. vibrato, tremolo, filter eller kornetthet).

**Egne presets:** trykk **LAGRE** og gi et navn. De lagres som filer i
`~/Library/Audio/Presets/SB Audio/Nordlys/` og kan kopieres mellom maskiner.

## MIDI-kontroll og Roland Fantom

Knotter og slidere på et keyboard kan styre Nordlys direkte. Det er laget et ferdig oppsett for **Roland Fantom**,
men alt fungerer med alle keyboard som sender MIDI CC.

**MIDI Learn:** høyreklikk en knott eller slider i Nordlys → *MIDI Learn*, og vri på knotten på keyboardet.
På lagsidene kan du velge *bare dette laget* eller *alle lag* (én knott styrer f.eks. cutoff på A–D samtidig).
Høyreklikk igjen for å fjerne koblingen. Knappen **MIDI** i toppfeltet viser hvor mange koblinger som finnes,
lister dem (klikk for å fjerne) og har *Fjern alle koblinger*. Mod wheel (CC 1), sustain (CC 64), bank select og
RPN/NRPN beholder sin vanlige funksjon og kan ikke læres.

**Roland Fantom:** Fantom-oppsettet er på fra start. Sett sonen på Fantom-en til EXT (grønn), trykk ASSIGN og spill.
Sender Fantom-en andre CC-numre, velg *MIDI → Koble til Fantom …*: Nordlys ber om knott 1–8 og slider 1–8 etter tur og
lærer det de sender, uten at noe må stilles inn på Fantom-en. Steg for steg: [Fantom-veiledning](docs/Fantom-veiledning.md).

Standardoppsettet (*MIDI → Bruk standard Fantom-oppsett*) bruker disse CC-numrene:

| Fantom    | CC | Nordlys                  | Fantom    | CC | Nordlys          |
|-----------|----|--------------------------|-----------|----|------------------|
| Knott 1   | 74 | Cutoff (alle lag)        | Slider 1  | 16 | Nivå lag A       |
| Knott 2   | 71 | Resonans (alle lag)      | Slider 2  | 17 | Nivå lag B       |
| Knott 3   | 73 | Attack (alle lag)        | Slider 3  | 18 | Nivå lag C       |
| Knott 4   | 72 | Release (alle lag)       | Slider 4  | 19 | Nivå lag D       |
| Knott 5   | 75 | Orb X                    | Slider 5  | 20 | Effekt 1 mix     |
| Knott 6   | 76 | Orb Y                    | Slider 6  | 21 | Effekt 2 mix     |
| Knott 7   | 91 | Reverb mix               | Slider 7  | 22 | Effekt 3 mix     |
| Knott 8   | 94 | Delay mix                | Slider 8  | 23 | Effekt 4 mix     |

Knott 1–4 bruker de vanlige GM-numrene (74 = cutoff, 71 = resonans osv.), som mange Roland-synther sender som standard.

- En knott som styrer **én** parameter er absolutt: knottens posisjon = parameterens verdi.
- En knott som styrer **alle lag** er relativ: lagene flyttes like mye, så forskjellen mellom dem beholdes.
  Helt ned eller helt opp samler dem.
- Bevegelsene sendes til Logic som parameterendringer, så de kan tas opp som automasjon (Latch/Touch).
- Koblingene lagres i Logic-prosjektet, og siste endrede oppsett brukes som standard i nye Nordlys-instanser
  (`~/Library/Application Support/SB Audio/Nordlys/MidiMap.xml`; finnes ikke fila, brukes Fantom-oppsettet).
  Presets endrer ikke koblingene.

## Bruk i Logic Pro

1. Lag et nytt **Software Instrument**-spor og velg *AU Instruments → SB Audio → Nordlys*.
2. Velg en preset og spill. Dra i Orb eller bruk modhjulet for å få lyden til å bevege seg.
3. For arp-presetene: trykk Play i Logic – arpeggiatoren følger prosjektets tempo.
4. Automatisering: alle kontroller (også Orb X/Y) kan automatiseres fra Logic.

## Bygge på Mac

Fra rotmappen (`SBAudio/`):

```bash
scripts/build.sh Nordlys
```

Se rotens `README.md` for krav og detaljer. Hvis Logic ikke viser pluginen:
*Logic Pro → Settings → Plug-in Manager → Reset & Rescan Selection*.

## Teknisk

- AU-type `aumu` (instrument), stereo ut, ingen latens. 16 stemmer polyfoni, sample-nøyaktig MIDI og arp.
- Wavetables lages prosedyralt ved oppstart (invers FFT) med båndbegrensede versjoner per oktav, så høye toner
  ikke aliaserer. Granulær syntese leser korn (Hann-vindu) fra de samme bankene.
- Filter: TPT state variable (Zavalishin/Simper), 24 dB = to kaskaderte trinn. Modulasjon oppdateres hver 16. sample,
  oscillatorer, filter og envelopes per sample.
- Kilde: `Source/SynthEngine.h` (stemmer, lag, modulasjon, arp, effekter), `Source/Wavetables.h` (bølgebanker), `Source/FxRack.h` (effektracket),
  `Source/Params.h` (parameter-ID-er og lister), `Source/PluginProcessor.*`, `Source/PluginEditor.*` (GUI),
  `Source/FactoryPresets.h`. Reverb og preset-håndtering ligger i `shared/sbaudio_common`.
- Parameter-ID-er og rekkefølgen i alle valglister må aldri endres (lagrede Logic-prosjekter) – bare legg til på slutten.

Omnisphere og Spectrasonics er varemerker for sine respektive eiere. Nordlys er en egen konstruksjon inspirert av
den generelle oppbygningen til slike synther; den bruker ingen lyder, kode eller grafikk fra dem.

JUCE er lisensiert under AGPLv3 / JUCE-lisens (gratis for personlig bruk under omsetningsgrensen).
