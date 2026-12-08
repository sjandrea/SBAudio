# Galder – vokalkjede med assistent

Galder er en Audio Unit / VST3-plugin som skal være «go to» på vokal: en komplett kjede med 18 moduler –
tonekorreksjon, harmonistemmer, opprydding (pust, plosiver, gate), stabilisator, dynamisk EQ, kompressorer,
de-esser, metning, unmask mot musikken, dobling, delay, reverb og limiter – og en **assistent** som lytter på vokalen
og foreslår innstillinger for hele kjeden. Funksjonsmessig dekker den alt i iZotope Nectar 5, og litt til.

![Galder](docs/screenshot.png)

## Oppbygging

- **Venstre:** Oversikt, Assistent og kjeden. Prikken slår en modul av/på, stolpen viser hvor mye den jobber
  akkurat nå. **Dra en modul opp eller ned for å endre rekkefølgen** (Tonehøyde/Harmoni står alltid først
  og Utgang alltid sist). Rekkefølgen lagres i presets og i Logic-prosjektet.
- **Oversikt:** spektrum inn/ut med EQ-kurven, tonen som synges (med avvik i cent og toneart) og ti
  hovedkontroller (Korreksjon, Stabilisering, Kompresjon, De-ess, Metning, Luft, Harmoni, Dimensjon, Delay,
  Reverb). En hovedkontroll slår på modulen sin når du drar i den.
- **Modulsider:** alle detaljparametere med egen visning (gain-reduksjon over tid, tonehøydekurve, EQ-graf,
  stabilisator-/unmask-bånd, metningskurve).
- **Bunnlinje:** Inngang, Utgang, Miks (parallell for hele kjeden) og Bredde, nivåmålere, LUFS (momentan/kort)
  og latensen pluginen rapporterer til Logic.

## Assistenten

1. Velg **Stil** (Pop, Rock, Hip-hop/rap, R&B/soul, Singer-songwriter, Ballade, Jazz, Elektronisk,
   Country/folk, Tale/podcast), **Rom** (Tørr, Nær, Naturlig, Romslig) og **Intensitet**.
2. Trykk **LYTT** og spill av en typisk del av sangen (helst med musikk på sidekjeden). Assistenten lytter til den har
   hørt ca. 15 sekunder vokal, eller til du trykker **FERDIG**.
3. Den måler bl.a.:
   - nivå, støygulv, dynamikk og crest-faktor,
   - toneomfang og stemmetype, toneart (a-moll, C-dur …) og hvor rent det synges (avvik i cent),
   - tonal balanse i tredjedels oktaver mot en målkurve for stilen, og resonanser,
   - s-lyder (styrke og frekvens), plosiver og pust per minutt,
   - forholdet mellom vokal og musikk (sidekjede).
4. Resultatet vises med forklaringer på norsk. **BRUK FORSLAG** setter hele kjeden (moduler av/på og alle
   verdier); **ANGRE** går tilbake til det du hadde. Stil, rom og intensitet kan endres etterpå – forslaget
   regnes ut på nytt fra samme analyse.

Eksempler: lavkuttet legges under den laveste tonen som synges, de-esseren stilles på frekvensen der
s-lydene faktisk ligger, tonekorreksjon slås på bare hvis sangen er merkbart uren, og
pust-/plosiv-/gate-modulene slås på bare hvis det er noe å fjerne.

Tonearten velges som den skalaen som rommer flest av tonene som synges. Den brukes i Tonehøyde bare når den er
sikker – minst ca. 85 % av tonene i skalaen og tydelig bedre enn nest beste. Ellers står korreksjonen på
kromatisk (nærmeste halvtone), for en skala som bommer trekker toner feil. Velg tonearten selv om du kjenner den.

Forslagene er forsiktige og nivåmatchet: inngangen settes til et fast arbeidsnivå for modulene, og utgangen tas
tilbake så vokalen kommer ut omtrent like sterk som den gikk inn (±1 dB). Kompresjonen er 2–6 dB i snitt mens det
synges (Hip-hop mest, Country/Jazz minst), og bare Hip-hop bruker to kompressorer.

Tonearten tilhører sangen, ikke presetet: fabrikkpresetene beholder tonearten du har valgt (eller den assistenten
fant). Er ingen toneart kjent, korrigerer presetene kromatisk. Effektpresets som er kromatiske med vilje (Robot)
beholder det.

## Modulene

| Modul | Hva den gjør |
|---|---|
| **Tonehøyde** | Tonekorreksjon mot toneart og skala (12 skalaer). *Speed* fra hard «autotune» til naturlig, *Humanize* (mykere ved tonestart), *Vibrato* (behold/fjern), *Shift* (±12 halvtoner) og *Formant*. |
| **Harmoni** | Fire diatoniske harmonistemmer (oktav ned til oktav opp) med nivå, panorering, formant og Humanize (små avvik i tone og timing). |
| **Pust** | Finner pust mellom frasene og demper dem. |
| **De-plosiv** | Demper bassmellet fra p og b mens det varer. |
| **Gate** | Demper støy og lekkasje mellom frasene. |
| **Nivå** | Vokal-rider som jevner ut nivået før kompressorene. |
| **Stabilisator** | 28 dynamiske bånd som tar resonanser og harde topper (som Nectars Vocal Stabilizer). |
| **EQ** | Åtte bånd (klokke, hyller, lav-/høykutt, notch) – hvert kan være dynamisk. |
| **Kompressor 1 og 2** | Digital, Vintage (VCA), Optisk og FET, med auto make-up, parallellmiks og sidekjede-HPF. |
| **De-esser** | Relativ deteksjon (virker likt på alle nivåer), splittbånd eller bredbånd, lytt-funksjon. |
| **Seriekompressor** | Opto → VCA → FET i serie. Tersklene ligger over sangens eget nivå (som settes raskt i starten og deretter følger sakte, over ca. 8 s), slik at høye fraser jevnes ut mot resten av låten. 0 % gir ingen kompresjon, 50 % gir typisk 1–2 dB og 100 % gir 5–7 dB. Make-up er fast, så den ikke motvirker utjevningen. |
| **Metning** | Tape, Rør, Varm, Konsoll, Retro og Klipp (2x oversampling) + *Luft* (exciter). Nivåuavhengig: kurven ser alltid vokalen som om den lå på −34 dBFS RMS, så Drive 0 dB gir en svak farge, 6 dB hørbar varme og 12–18 dB tydelig forvrengning, uansett opptaksnivå. |
| **Unmask** | Sammenligner vokalen med musikken på sidekjeden i 16 bånd og løfter vokalen der den maskeres. |
| **Dimensjon** | Dobling, Chorus, Ensemble og Haas – bassen holdes i midten. Bredden krever stereo ut (velg *Mono → Stereo* på et monospor); i ren mono blir det dobling/chorus uten bredde. |
| **Delay** | Tempo-synk (1/32 til 1/1, punktert og triol), ping-pong, Digital/Tape/Analog/Lo-fi, ducking og **KAST**. |
| **Reverb** | Aura-motoren (seks algoritmer), predelay, ducking og **KAST**. |
| **Utgang** | Look-ahead limiter (alltid siste trinn) med tak og release. |

### KAST (ord for ord)

Nectar 5 har «Moments» (en ARA-plugin der du markerer enkeltord). I Galder gjør du det samme med
automasjon: slå på **Delay → Kast** eller **Reverb → Kast** bare på ordene som skal kastes, og velg
**Bare kast** hvis effekten ellers skal være av. Det er vanlige automasjonsparametere i Logic.

## Presets

23 fabrikkpresets: Start, Pop, Rock, Rap, R&B, Ballade, Singer-songwriter, Jazz, Country, Elektronisk (hard tune),
Tonekorreksjon, Harmoni, effekter (Telefon, Robot, Kast), Tale (Podcast, Radio), Bakgrunnsvokal og
«Opptak: Rydd opp». Egne presets lagres i `~/Library/Audio/Presets/SB Audio/Galder`.

Metningen er også satt forsiktig: de fleste presetene legger forvrengning 25–30 dB under vokalen; Rock Skitten
og Telefon er tydelig skitne med vilje (målt i samme rapport, kolonnen «metn»).
Feilsøking av klikk: `GALDER_CLICKSCAN="<preset>"` lister tidspunkter der en preset legger til energi over 9 kHz,
`GALDER_SCAN_SET="pt_on=0,…"` slår av moduler for å finne kilden, og `GALDER_CLICKDIAG="t0,t1"` (med `GALDER_MARKS`)
viser tonehøyde, korreksjon og pitch marks rundt hvert klikk.

Kompresjonen er satt forsiktig og målt på ekte vokal (`GALDER_COMP_ONLY=1`, gjennomsnittlig gain reduction mens det synges).
For en vokal på ca. −20 dBFS RMS gir de myke presetene 1–3 dB, Pop/R&B/Ballade/Country 2–4 dB, Rock/Rap 3–5 dB og
Rock Skitten/Radio 5–7 dB. Er vokalen 10 dB varmere, øker det til ca. 4–6, 6–7, 8–9 og 8–13 dB. Assistenten setter
først inngangsnivået, så forslagene gir 3–8 dB uansett opptaksnivå.

## Bruk i Logic Pro

1. Sett **Galder** på vokalsporet (*Audio Units → SLOWHAND → Galder*). På et monospor: velg **Mono → Stereo**, ellers
   blir Dimensjon, harmonistemmenes panorering og reverbens bredde mono.
2. **Sidekjede (anbefalt):** velg en bus med musikken uten vokal i *Side Chain*-menyen øverst i plugin-vinduet.
   Da kan assistenten høre musikken, og Unmask virker.
3. Åpne **Assistent**, velg stil og trykk **LYTT** mens sangen spiller. Trykk **BRUK FORSLAG**.
4. Finjuster med hovedkontrollene på Oversikt, eller gå inn i modulene.

Latens: ca. 2,5 ms uten tonekorreksjon/harmoni, ca. 36 ms når Tonehøyde eller Harmoni er på. Logic kompenserer
automatisk; ved innspilling bør Tonehøyde og Harmoni være av (eller bruk Logics *Low Latency Mode*).

Tonekorreksjon og harmoni virker best på tørr vokal (ett spor, uten romklang, dobling eller chorus). Legg derfor
Tonehøyde først i kjeden – det er standard – og ikke på en ferdigmikset eller våt vokal.

## Bygge på Mac

Galder ligger i SLOWHAND-samlingen. Fra rotmappen (`SBAudio/`):

```bash
scripts/build.sh Galder
```

Bygget kjører testene i `tests/` først. Skjermbildet i `docs/` lages med
`build/plugins/Galder/tests/GalderTests_artefacts/Release/GalderTests --screenshot plugins/Galder/docs/screenshot.png`.

**Test på ekte vokal** (egne lydfiler, kjøres ikke av bygget):

```bash
build/plugins/Galder/tests/GalderTests_artefacts/Release/GalderTests --ekte --ut build/galder-ekte --musikk musikk.wav vokal1.wav vokal2.wav
```

For hver fil måles tonehøyden med en uavhengig referanse (McLeod/NSDF med harmonisk oktavkontroll) og Galder
sjekkes mot den: trackeren, toneomfang og toneart, latens/fase, transponering, hard og naturlig korreksjon,
klikk, harmoni, assistentkjeden i alle stiler (med musikken på sidekjeden), at pust/gate/de-plosiv lar sangen
være og at de-esseren tar s-lyder, og alle presets. Våte/behandlede filer (mye stereo) får tonehøydemålene som
info. Resultatet lagres som lydfiler i `--ut`-mappen (tørr, shift, hard/naturlig korreksjon, harmoni, tre stiler).
Hvis Logic ikke viser pluginen: *Logic Pro → Settings → Plug-in Manager → Reset & Rescan Selection*.

## Teknisk

- **Tonehøyde:** YIN på et signal desimert til ca. 12 kHz, forfinet med full oppløsning og sentrert på
  analysetidspunktet. Oktaven avgjøres av de harmoniske i spekteret (ekte stemmer har ofte 2. harmoniske 20 dB
  over grunntonen; stemmer med sterk 3. harmoniske sjekkes også mot hz/3), og en median-vakt over de rå estimatene tar enkeltstående hopp. Omforming med TD-PSOLA
  (pitch marks justert mot bølgeformen, syntese-avstand fra den lokale perioden, fase låst til originalen når
  tonen ikke flyttes) og formantskift ved resampling av kornene. Hvert korn legges ut før første sample spilles,
  også når neste korn er lengre (ustemt → stemt, fallende tone), og overgangene mellom stemt og ustemt holdes i fase,
  så det ikke blir klikk. Naturlig korreksjon følger nye toner med en gang
  og slipper glid og scoops gjennom. Fast latens 2,5 × lengste periode (75 Hz) + 32 samples, rapportert bare når
  Tonehøyde/Harmoni er på (med myk overgang).
- **Testet** (`tests/GalderTests.cpp`, 64 kontroller): tonedeteksjon 82–880 Hz innen 8 cent, transponering innen
  15 cent, korreksjon, vibrato (fjernet til 2 cent RMS), harmoniintervaller, de-esser/gate/limiter/kompressorer,
  assistentens analyse av syntetisk vokal (toneart, intonasjon, omfang, s-lyder, musikk), latens, alle moduler på
  ved 44,1/48/96 kHz mono/stereo og ulike blokkstørrelser, alle presets, lagring av tilstand og kjederekkefølge,
  og alle sider i editoren.
- **Testet på ekte vokal** (`--ekte`, se over; 155 kontroller på sju opptak): trackeren enig med referansen i
  98–99 % av rammene på tørr vokal (median 4–5 cent), hard korreksjon fra 15–18 til ca. 1 cent median avvik,
  transponering 99 % innen 50 cent, diatonisk ters 93–95 % riktig tone, ingen klikk (< 0,2 % av rammene),
  assistentkjeden under taket i alle stiler (ca. 6 % CPU av sanntid), de-esser −7 til −9 dB på s-lyder og
  ca. −1 dB på vokaler.
- Ingen allokering i lydtråden: parametere slås opp via en sortert tabell, assistenten fanger lyd i forhåndsallokerte
  buffere og analyserer i en egen tråd.
- Kilde: `Source/PitchEngine.h` (tonehøyde/harmoni), `Source/Dynamics.h`, `Source/ToneModules.h`,
  `Source/SpaceModules.h` (DSP), `Source/VocalAssistant.*` (analyse og forslag), `Source/Params.h` (alle
  parametere), `Source/PluginProcessor.*`, `Source/PluginEditor.*` og `Source/Ui*` (GUI).

JUCE er lisensiert under AGPLv3 / JUCE-lisens (gratis for personlig bruk under omsetningsgrensen).
