# Nordlys og Roland Fantom – brukerveiledning

Med denne veiledningen styrer du Nordlys med knottene og sliderne på Fantom-en.
Nordlys har et ferdig Fantom-oppsett fra start, så som regel trenger du bare å gjøre stegene under én gang.

## 1. Koble til

1. Koble Fantom-en til Macen med en **USB-kabel**.
2. Åpne Logic og lag et **Software Instrument**-spor med **Nordlys**
   (*AU Instruments → SLOWHAND → Nordlys*). Velg sporet, så Fantom-en spiller på det.

## 2. Still inn Fantom-en (én gang)

1. **Sett sonen til EXT:** hold inne **SHIFT** og trykk **ZONE INT/EXT** for sonen du spiller på,
   til knappen lyser **grønt**. Da går tangentene og knottene til Logic.
2. **Trykk ASSIGN**, så knottene og sliderne sender til Nordlys.
   Tips: trykker du **PAN/LEVEL + ASSIGN** samtidig (ASSIGN 2 / SYSTEM), gjelder innstillingen i alle scener.
3. Lagre scenen på Fantom-en (**WRITE**), så slipper du å gjøre dette igjen.

> Står Fantom-en på **PAN/LEVEL**, styrer knottene panorering og sliderne volum i Fantom-sonene, og de styrer ikke Nordlys.

## 3. Spill

Vri på knottene. Slik er de koblet:

| Fantom   | Nordlys                     | Fantom   | Nordlys           |
|----------|-----------------------------|----------|-------------------|
| Knott 1  | Cutoff (alle lag)           | Slider 1 | Nivå lag A        |
| Knott 2  | Resonans (alle lag)         | Slider 2 | Nivå lag B        |
| Knott 3  | Attack (alle lag)           | Slider 3 | Nivå lag C        |
| Knott 4  | Release (alle lag)          | Slider 4 | Nivå lag D        |
| Knott 5  | Orb X                       | Slider 5 | Effekt 1 mix      |
| Knott 6  | Orb Y                       | Slider 6 | Effekt 2 mix      |
| Knott 7  | Reverb mix                  | Slider 7 | Effekt 3 mix      |
| Knott 8  | Delay mix                   | Slider 8 | Effekt 4 mix      |

Knappen **MIDI** øverst i Nordlys viser hvor mange koblinger som er aktive (normalt «MIDI 16»).

## 4. Hvis knottene ikke virker: «Koble til Fantom»

Fantom-en sender ikke alltid de samme MIDI-numrene som Nordlys venter på. Da lar du Nordlys lære dem:

1. Klikk **MIDI** øverst i Nordlys → **Koble til Fantom …**
2. Nordlys ber deg om én kontroll om gangen: «Vri Knott 1 på Fantom-en», så Knott 2 osv., og deretter Slider 1–8.
   Vri eller dra den kontrollen Nordlys ber om, så går den videre av seg selv.
3. Svarer ikke en kontroll, trykker du **Hopp over**. Med **Avbryt** beholder du det gamle oppsettet.
4. Når siste slider er ferdig, er Fantom-en koblet til.

![Koble til Fantom](fantom-veiviser.png)

Det tar rundt et halvt minutt. Oppsettet lagres og brukes automatisk i alle nye Nordlys-instanser.

Kommer det en gul melding om at kontrollen sender det samme som en du allerede har koblet, står Fantom-en
sannsynligvis på PAN/LEVEL. Trykk **ASSIGN** og prøv igjen.

## Godt å vite

- **Knotter som styrer alle lag** (1–4) flytter lagene like mye, så forskjellen mellom dem beholdes.
  Vri helt ned eller helt opp for å samle dem.
- **Automasjon:** Bevegelsene sendes til Logic som vanlige parameterendringer. Sett sporet på *Latch* eller *Touch*
  for å ta dem opp.
- **Presets** endrer ikke koblingene.
- **Egne koblinger:** Høyreklikk en hvilken som helst knott i Nordlys → **MIDI Learn**, og vri på en knott
  på Fantom-en. Høyreklikk igjen for å fjerne koblingen.
- **Tilbake til standard:** *MIDI → Bruk standard Fantom-oppsett*.
- Modhjulet, sustainpedalen og bank select beholder sin vanlige funksjon.
