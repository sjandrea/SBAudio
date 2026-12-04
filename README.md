# SLOWHAND

Audio Unit- og VST3-plugins for Logic Pro.

| Plugin | Hva den gjør |
|---|---|
| [VoxPilot](plugins/VoxPilot/README.md) | Automatisk vokal-rider |
| [PrismEQ](plugins/PrismEQ/README.md) | Dynamisk parametrisk EQ (à la Pro-Q) for vokal og akustisk gitar |
| [OptoTube](plugins/OptoTube/README.md) | Opto/rør-kompressor (LA-2A møter CL 1B) for vokal og akustisk gitar |
| [Ember](plugins/Ember/README.md) | Multiband-metning (à la Saturn) med vokal-presets |
| [Aura](plugins/Aura/README.md) | Enkel reverb for vokal og akustisk gitar (hall, plate, rom, kammer, vintage) |
| [Foss](plugins/Foss/README.md) | Smart EQ for tonal balanse: Learn mot målprofil (à la smart:EQ) + adaptiv Recover/Tame (à la Gullfoss) |
| [VoxHeat](plugins/VoxHeat/README.md) | Vokal-saturator med TG-konsoll- og rørkarakter, vern mot sprø S-lyder og plosiver |
| [Nordlys](plugins/Nordlys/README.md) | Atmosfærisk synth (instrument) med 4 lag, granulær syntese, Orb og arpeggiator (à la Omnisphere) |
| [Domina](plugins/Domina/README.md) | Smart mastering (à la LANDR): analyse, stil, loudness-mål, multiband-kompresjon og true-peak-limiter |
| [Stressulf](plugins/Stressulf/README.md) | Karakterkompressor (à la Distressor): fast terskel, ratio 1:1–NUKE og OPTO, Dist 2/3, detektor-HP/band og SMASH |
| [Dovregubben](plugins/Dovregubben/README.md) | Karakter-delay (à la Valhalla Delay): Tape, HiFi, BBD, Digital, Pitch, Reverse og Ghost, med dobling, ducking og diffusjon |
| [Renske](plugins/Renske/README.md) | Reparasjonskjede (à la RX): de-clip, de-click, de-crackle, munnklikk, de-hum, de-plosive, de-bleed, de-noise, publikumsstøy, dialog-isolering, de-reverb, pustekontroll, de-ess og rebalanse, med assistent |
| [Delta](plugins/Delta/README.md) | Nevral stem splitter (à la Logic Stem Splitter, UVR, SpectralLayers, MVSEP og Moises): vokal, trommer, bass, gitar, piano og resten, forfining, lead/kor, mikser, tempo/toneart og eksport |

## Bygge på Mac

Krav: macOS 11+, Xcode Command Line Tools (`xcode-select --install`) og CMake (`brew install cmake`).

```bash
scripts/build.sh VoxPilot      # én plugin
scripts/build.sh --all         # alle
```

Skriptet laster ned JUCE 8 automatisk (første gang), bygger universelle AU/VST3 (Apple Silicon + Intel),
installerer i `~/Library/Audio/Plug-Ins/`, ad-hoc-signerer, kjører `auval` og legger kopier i `dist/`.
Start Logic på nytt etterpå.

### Grafisk installasjonsprogram

```bash
scripts/build.sh --all             # bygger alt og lager dist/SLOWHAND-<versjon>.dmg og .pkg
scripts/make-installer-app.sh      # bare diskbildet, av det som ligger i dist/
```

**Nye plugins kommer med automatisk.** Alle mapper i `plugins/` med en ferdig bygget plugin i `dist/` havner i
installasjonsfilene, og `scripts/build.sh` lager dem på nytt etter hvert bygg (`SBAUDIO_NO_INSTALLER=1` hopper over).
Mangler `docs/installer.txt`, brukes starten av README-en. Mangler `docs/screenshot.png`, får kortet et navneskilt.

**Versjoner og release:** installasjonsfilen har eget versjonsnummer i `VERSION` (1.x.0). Hver gang den endres,
lager du en ny versjon. Skriptet øker x, committer, tagger og pusher, og GitHub bygger alt og legger diskbildet ut som
release:

```bash
scripts/release.sh        # f.eks. 1.3.0 -> 1.4.0
```

![SLOWHAND Installer](installer/screenshot.jpg)

Diskbildet inneholder **SLOWHAND Installer.app**. Appen viser alle plugins som kort med et bilde og en kort
beskrivelse. Klikk på et kort for å velge det bort eller inn, velg AU og/eller VST3 nederst og trykk **Installer**.
Plugins som allerede er installert, får merket *INSTALLERT*. Appen ber om administratorpassord og installerer i
`/Library/Audio/Plug-Ins`. Den kan også fjerne gamle kopier i `~/Library/Audio/Plug-Ins` fra `scripts/build.sh`.

Kortene bygges av `plugins/<Navn>/docs/screenshot.png` (bildet) og `plugins/<Navn>/docs/installer.txt` (2–3 setninger).
Pluginene vises gruppert etter `plugins/<Navn>/docs/category.txt`: kompressorer og dynamikk, EQ, metning, romklang og
delay, mastering og til slutt instrumenter. Kategoriene og rekkefølgen står i `scripts/categories.sh`, og pkg-en
grupperer på samme måte.
Undertittelen hentes fra første linje i pluginens `README.md`. Kildekoden ligger i `installer/SBAudioInstaller.swift`.

Appen og pluginene i den signeres med Developer ID (se **Signering og notarisering** under).

### Installasjonspakke (.pkg)

```bash
scripts/build.sh --all
scripts/make-installer.sh          # -> dist/SLOWHAND-<versjon>.pkg
```

Pakken installerer for alle brukere: AU i `/Library/Audio/Plug-Ins/Components`, VST3 i
`/Library/Audio/Plug-Ins/VST3`. Installasjonsprogrammet viser alltid en liste der brukeren krysser av hvilke plugins
som skal installeres, og kan åpne hver plugin for å velge bort AU eller VST3.
Installasjonen krever administratorpassord.

Pakken signeres med Developer ID Installer (se under).

### Signering og notarisering

Plugins, installasjonsappen, `.dmg` og `.pkg` signeres med SLOWHANDs Developer ID (team `FHP3W28FT6`, sertifikatene
gjelder til januar 2028). `scripts/signing.sh` finner sertifikatene i nøkkelringen; uten dem blir alt ad-hoc-signert.

- **Notarisering** (Apple godkjenner filene, så macOS åpner dem uten advarsel): `SBAUDIO_NOTARIZE=1` foran
  `scripts/make-installer-app.sh` / `scripts/make-installer.sh`. Lokalt brukes nøkkelringprofilen `SLOWHAND`, laget med
  `xcrun notarytool store-credentials SLOWHAND --apple-id <Apple-ID> --team-id FHP3W28FT6` (app-spesifikt passord fra
  account.apple.com). GitHub notariserer alltid ved release.
- **GitHub**: `scripts/setup-ci-signing.sh` legger sertifikatene og notariseringsinnloggingen inn som hemmeligheter i
  repoet (kjøres én gang, og på nytt når sertifikatene fornyes). Uten hemmelighetene bygger GitHub ad-hoc-signert som før.
- **Nytt sertifikat**: Xcode › Settings › Apple Accounts › teamet › Manage Certificates (bare kontoinnehaveren). Mangler
  mellomsertifikatet «Developer ID Certification Authority (G2)» i nøkkelringen, feiler signeringen med
  «unable to build chain»; det hentes fra apple.com/certificateauthority.

Har du installert med `scripts/build.sh`, ligger det også kopier i `~/Library/Audio/Plug-Ins`. Slett dem der, så Logic
ikke finner to versjoner.

### GitHub

Workflowen `.github/workflows/build-macos.yml` bygger og validerer alle plugins ved hver push og legger dem ved
som nedlastbare artefakter: `SLOWHAND-Installer-App` (diskbilde med installasjonsappen), `SLOWHAND-Installer` (pakken) og `SLOWHAND-plugins` (løse plugins). Løse plugins kan kopieres rett til
`~/Library/Audio/Plug-Ins/Components/`; de er signert med Developer ID (bygg uten hemmelighetene: kjør først
`xattr -dr com.apple.quarantine <Plugin>.component`).

JUCE er lisensiert under AGPLv3 / JUCE-lisens (gratis for personlig bruk under omsetningsgrensen).
