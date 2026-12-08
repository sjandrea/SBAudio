#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PitchEngine.h"
#include "ToneModules.h"
#include "SpaceModules.h"

/*  Every parameter of Galder, described once. The processor builds its layout from this table and the
    editor builds the module pages from it.

    NB: parameter IDs must never change once the plug-in is in use (Logic projects and automation).
    Only append new parameters.
*/
namespace galder
{
    /** UTF-8 literal -> juce::String (never build a juce::String from a plain literal with æøå). */
    inline juce::String u8s (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
    inline juce::StringArray u8list (std::initializer_list<const char*> items)
    {
        juce::StringArray a;
        for (auto* s : items) a.add (u8s (s));
        return a;
    }

    //==========================================================================
    // Modules. The order here is the default processing order.
    enum ModuleId
    {
        ModPitch, ModHarmony, ModBreath, ModPlosive, ModGate, ModLevel, ModStabilizer, ModEq, ModComp1,
        ModDeEss, ModSerial, ModComp2, ModSaturation, ModUnmask, ModDimension, ModDelay, ModReverb, ModLimiter,
        numModules
    };

    struct ModuleInfo { const char* prefix; const char* name; const char* shortName; const char* about; };

    inline const ModuleInfo& moduleInfo (int m)
    {
        static const ModuleInfo info[numModules] = {
            { "pt", "Tonehøyde", "PITCH", "Stemmer vokalen mot toneart og skala. Lav Speed = hard «autotune»-effekt, høy = naturlig korreksjon. Formant og Shift gir stemmemodulering." },
            { "hm", "Harmoni", "HARMONY", "Opptil fire harmonistemmer som følger tonearten (diatonisk), med egen panorering, nivå og formant. Behandles sammen med Tonehøyde." },
            { "br", "Pust", "BREATH", "Finner pust mellom frasene og demper dem – uten å kutte dem bort." },
            { "pl", "De-plosiv", "PLOSIVE", "Finner lavfrekvente smell fra p og b og demper bassen bare mens de varer." },
            { "gt", "Gate", "GATE", "Demper støy og lekkasje mellom frasene." },
            { "lv", "Nivå", "LEVEL", "Vokal-rider: jevner ut nivået mellom svake og sterke partier før kompressorene." },
            { "st", "Stabilisator", "STABILIZER", "Finner resonanser og harde topper som stikker ut, og demper dem dynamisk – bånd for bånd." },
            { "eq", "EQ", "EQ", "Åtte bånd, hvert kan være statisk eller dynamisk (reagerer bare når frekvensområdet blir for sterkt)." },
            { "c1", "Kompressor 1", "COMP 1", "Kompressor med fire karakterer: Digital (ren), Vintage (VCA), Optisk (myk, programavhengig) og FET (rask og aggressiv)." },
            { "ds", "De-esser", "DE-ESSER", "Demper skarpe s- og t-lyder. Relativ deteksjon – virker likt uansett nivå." },
            { "sc", "Seriekompressor", "SERIAL COMP", "Tre kompressorer i serie (opto-utjevner, VCA-kropp, FET-topper). Får vokalen frem uten å klemme den flat." },
            { "c2", "Kompressor 2", "COMP 2", "Ekstra kompressor, f.eks. en mykere optisk etter de-esseren." },
            { "sa", "Metning", "SATURATION", "Seks typer metning (2x oversampling) og Luft – en exciter som gir glans øverst." },
            { "um", "Unmask", "UNMASK", "Sammenligner vokalen med musikken på sidekjeden og løfter vokalen der den blir maskert." },
            { "dm", "Dimensjon", "DIMENSION", "Dobling, chorus, ensemble og Haas-bredde. Bassen holdes i midten." },
            { "dl", "Delay", "DELAY", "Tempo-synket delay med ping-pong, ducking og fire typer. KAST sender enkeltord inn i delayen." },
            { "rv", "Reverb", "REVERB", "Romklang fra Aura-motoren: seks algoritmer, ducking og KAST for enkeltord." },
            { "lm", "Utgang", "OUTPUT", "Look-ahead limiter, utgangsnivå, bredde og miks av hele kjeden." },
        };
        return info[std::clamp (m, 0, numModules - 1)];
    }

    /** Modules that can be moved in the chain (Harmony follows Pitch, the output stage is always last). */
    inline bool isReorderable (int m) { return m != ModHarmony && m != ModLimiter; }

    inline std::vector<int> defaultChain()
    {
        std::vector<int> c;
        for (int m = 0; m < numModules; ++m) if (isReorderable (m)) c.push_back (m);
        return c;
    }

    //==========================================================================
    enum class Unit { None, Db, Percent, Ms, Hz, Seconds, Semis, Ratio, Pan };
    enum class Kind { Float, Choice, Bool };

    struct ParamSpec
    {
        juce::String id, name;
        Kind kind = Kind::Float;
        float min = 0, max = 1, def = 0, centre = 0;   // centre > 0: skewed range with this value in the middle
        Unit unit = Unit::None;
        juce::StringArray choices;
        int module = -1;   // -1 = global
        juce::String tip;
        float step = 0.0f;
    };

    inline juce::String formatValue (float v, Unit u)
    {
        using juce::String;
        switch (u)
        {
            case Unit::Db:      return (v > 0.05f ? "+" : "") + String (v, std::abs (v) < 10.0f ? 1 : 1) + " dB";
            case Unit::Percent: return String (juce::roundToInt (v)) + " %";
            case Unit::Ms:      return v < 10.0f ? String (v, 1) + " ms" : String (juce::roundToInt (v)) + " ms";
            case Unit::Hz:      return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : (v < 10.0f ? String (v, 2) : String (juce::roundToInt (v))) + " Hz";
            case Unit::Seconds: return String (v, 2) + " s";
            case Unit::Semis:   return (v > 0.005f ? "+" : "") + String (v, 1) + " st";
            case Unit::Ratio:   return String (v, v < 10.0f ? 1 : 0) + ":1";
            case Unit::Pan:     return std::abs (v) < 0.5f ? String ("C") : (v < 0 ? "L" : "R") + String (juce::roundToInt (std::abs (v)));
            default:            return String (v, 2);
        }
    }

    inline const juce::StringArray& styleNames()
    {
        static const juce::StringArray s = u8list ({ "Pop", "Rock", "Hip-hop / rap", "R&B / soul", "Singer-songwriter", "Ballade",
                                                     "Jazz", "Elektronisk", "Country / folk", "Tale / podcast" });
        return s;
    }
    inline const juce::StringArray& spaceNames()
    {
        static const juce::StringArray s = u8list ({ "Tørr", "Nær", "Naturlig", "Romslig" });
        return s;
    }

    inline juce::StringArray intervalNames()
    {
        juce::StringArray a;
        for (auto& iv : intervals()) a.add (u8s (iv.name));
        return a;
    }

    //==========================================================================
    inline const std::vector<ParamSpec>& paramSpecs()
    {
        static const std::vector<ParamSpec> specs = []
        {
            std::vector<ParamSpec> v;
            auto F = [&] (const char* id, const char* name, float mn, float mx, float def, Unit u, int mod, const char* tip, float centre = 0.0f, float step = 0.0f)
            {
                ParamSpec s; s.id = id; s.name = u8s (name); s.kind = Kind::Float; s.min = mn; s.max = mx; s.def = def; s.unit = u;
                s.module = mod; s.tip = u8s (tip); s.centre = centre; s.step = step; v.push_back (s);
            };
            auto C = [&] (const char* id, const char* name, juce::StringArray choices, int def, int mod, const char* tip)
            {
                ParamSpec s; s.id = id; s.name = u8s (name); s.kind = Kind::Choice; s.choices = choices; s.def = (float) def;
                s.min = 0; s.max = (float) (choices.size() - 1); s.module = mod; s.tip = u8s (tip); v.push_back (s);
            };
            auto B = [&] (const char* id, const char* name, bool def, int mod, const char* tip)
            {
                ParamSpec s; s.id = id; s.name = u8s (name); s.kind = Kind::Bool; s.def = def ? 1.0f : 0.0f; s.max = 1;
                s.module = mod; s.tip = u8s (tip); v.push_back (s);
            };
            auto on = [&] (int mod, bool def)
            {
                const juce::String id = juce::String (moduleInfo (mod).prefix) + "_on";
                ParamSpec s; s.id = id; s.name = u8s (moduleInfo (mod).name) + " på"; s.kind = Kind::Bool; s.def = def ? 1.0f : 0.0f; s.max = 1;
                s.module = mod; s.tip = u8s ("Slår modulen av og på."); v.push_back (s);
            };

            // ---- global
            F ("in_gain", "Inngang", -24, 24, 0, Unit::Db, -1, "Nivå inn i kjeden. Assistenten setter den så vokalen treffer et godt arbeidsnivå.");
            F ("out_gain", "Utgang", -24, 24, 0, Unit::Db, -1, "Nivå ut av pluginen.");
            F ("mix", "Miks", 0, 100, 100, Unit::Percent, -1, "Blanding av tørt og behandlet signal for hele kjeden (parallell behandling).");
            F ("width", "Bredde", 0, 200, 100, Unit::Percent, -1, "Stereobredde ut: 0 % = mono, 100 % = uendret, 200 % = ekstra bred.");
            C ("as_style", "Stil", styleNames(), 0, -1, "Sjangeren assistenten lager kjeden for.");
            F ("as_intensity", "Intensitet", 0, 100, 60, Unit::Percent, -1, "Hvor kraftig assistenten behandler: lav = forsiktig og naturlig, høy = tydelig produsert.");
            C ("as_space", "Rom", spaceNames(), 2, -1, "Hvor mye rom (reverb/delay) assistenten legger på.");

            // ---- pitch
            on (ModPitch, false);
            C ("pt_key", "Toneart", keyNames(), 0, ModPitch, "Grunntonen. Assistenten finner tonearten for deg.");
            C ("pt_scale", "Skala", scaleNames(), Chromatic, ModPitch, "Tonene vokalen kan trekkes mot. Kromatisk = nærmeste halvtone.");
            F ("pt_amount", "Korreksjon", 0, 100, 80, Unit::Percent, ModPitch, "Hvor langt tonen trekkes mot riktig note.");
            F ("pt_speed", "Speed", 0, 400, 25, Unit::Ms, ModPitch, "Hvor raskt korreksjonen skjer. 0 ms = hard, robotaktig effekt; 50–150 ms = naturlig.", 40.0f);
            F ("pt_human", "Humanize", 0, 100, 30, Unit::Percent, ModPitch, "Lar starten på hver tone (glid og scoops) leve, og korrigerer resten.");
            F ("pt_vibrato", "Vibrato", 0, 100, 100, Unit::Percent, ModPitch, "Hvor mye av den naturlige vibratoen som beholdes.");
            F ("pt_shift", "Shift", -12, 12, 0, Unit::Semis, ModPitch, "Transponerer vokalen (halvtoner).", 0.0f, 0.1f);
            F ("pt_formant", "Formant", -12, 12, 0, Unit::Semis, ModPitch, "Flytter klangen (formantene) uten å endre tonen: ned = mørkere/større, opp = lysere/mindre.", 0.0f, 0.1f);
            F ("pt_mix", "Miks", 0, 100, 100, Unit::Percent, ModPitch, "Blanding av korrigert og original vokal.");

            // ---- harmony
            on (ModHarmony, false);
            F ("hm_level", "Harmoninivå", -24, 6, -3, Unit::Db, ModHarmony, "Samlet nivå for harmonistemmene.");
            F ("hm_human", "Humanize", 0, 100, 30, Unit::Percent, ModHarmony, "Små variasjoner i timing og tonehøyde, så stemmene låter som egne sangere.");
            const int defInt[4] = { 8, 4, 10, 12 };
            const float defPan[4] = { -60, 60, -30, 30 };
            for (int k = 1; k <= 4; ++k)
            {
                const juce::String p = "hm" + juce::String (k) + "_";
                const juce::String nm = "Stemme " + juce::String (k) + " ";
                auto store = [&] (ParamSpec s) { v.push_back (s); };
                ParamSpec s;
                s = {}; s.id = p + "on"; s.name = nm + u8s ("på"); s.kind = Kind::Bool; s.def = k <= 2 ? 1.0f : 0.0f; s.max = 1; s.module = ModHarmony; s.tip = u8s ("Slår stemmen av og på."); store (s);
                s = {}; s.id = p + "int"; s.name = nm + "intervall"; s.kind = Kind::Choice; s.choices = intervalNames(); s.def = (float) defInt[k - 1]; s.max = 12; s.module = ModHarmony; s.tip = u8s ("Intervallet fra hovedstemmen, i tonearten/skalaen fra Tonehøyde."); store (s);
                s = {}; s.id = p + "gain"; s.name = nm + u8s ("nivå"); s.kind = Kind::Float; s.min = -24; s.max = 6; s.def = -6; s.unit = Unit::Db; s.module = ModHarmony; s.tip = u8s ("Nivået på stemmen."); store (s);
                s = {}; s.id = p + "pan"; s.name = nm + "pan"; s.kind = Kind::Float; s.min = -100; s.max = 100; s.def = defPan[k - 1]; s.unit = Unit::Pan; s.module = ModHarmony; s.tip = u8s ("Plassering i stereobildet."); store (s);
                s = {}; s.id = p + "formant"; s.name = nm + "formant"; s.kind = Kind::Float; s.min = -6; s.max = 6; s.def = 0; s.unit = Unit::Semis; s.step = 0.1f; s.module = ModHarmony; s.tip = u8s ("Klangen til stemmen: ned = mørkere, opp = lysere."); store (s);
            }

            // ---- repair
            on (ModBreath, false);
            F ("br_reduce", "Demping", 0, 30, 10, Unit::Db, ModBreath, "Hvor mye pust dempes.");
            F ("br_sens", "Følsomhet", 0, 100, 50, Unit::Percent, ModBreath, "Høyere = flere og sterkere lyder regnes som pust.");
            on (ModPlosive, false);
            F ("pl_sens", "Følsomhet", 0, 100, 50, Unit::Percent, ModPlosive, "Høyere = også svakere smell fanges.");
            F ("pl_freq", "Frekvens", 60, 300, 150, Unit::Hz, ModPlosive, "Under denne frekvensen dempes smellet.");
            F ("pl_reduce", "Demping", 0, 24, 12, Unit::Db, ModPlosive, "Maks demping av bassen under et smell.");
            on (ModGate, false);
            F ("gt_thresh", "Terskel", -80, -10, -50, Unit::Db, ModGate, "Under dette nivået lukkes gaten.");
            F ("gt_range", "Demping", 0, 60, 20, Unit::Db, ModGate, "Hvor mye gaten demper når den er lukket.");
            F ("gt_attack", "Attack", 0.1f, 20, 1, Unit::Ms, ModGate, "Hvor raskt gaten åpner.", 2.0f);
            F ("gt_hold", "Hold", 0, 500, 60, Unit::Ms, ModGate, "Hvor lenge gaten holdes åpen etter at nivået faller.");
            F ("gt_release", "Release", 5, 1000, 150, Unit::Ms, ModGate, "Hvor raskt gaten lukkes.", 120.0f);
            on (ModLevel, false);
            F ("lv_target", "Mål", -36, -6, -18, Unit::Db, ModLevel, "Nivået rideren sikter mot (RMS).");
            F ("lv_range", "Maks endring", 0, 12, 6, Unit::Db, ModLevel, "Hvor mye nivået kan heves eller senkes.");
            F ("lv_speed", "Speed", 50, 3000, 400, Unit::Ms, ModLevel, "Hvor raskt nivået følges.", 400.0f);

            // ---- stabilizer
            on (ModStabilizer, false);
            F ("st_amount", "Mengde", 0, 100, 40, Unit::Percent, ModStabilizer, "Hvor kraftig resonansene dempes.");
            F ("st_speed", "Speed", 0, 100, 50, Unit::Percent, ModStabilizer, "Lav = rolig og jevn, høy = følger raske endringer.");
            F ("st_select", "Selektivitet", 0, 100, 50, Unit::Percent, ModStabilizer, "Høy = reagerer også på små topper.");
            F ("st_low", "Lav", 0, 100, 50, Unit::Percent, ModStabilizer, "Mengde i bunnen (under ~300 Hz): rumling, dønn og nærhetseffekt.");
            F ("st_mid", "Mellom", 0, 100, 100, Unit::Percent, ModStabilizer, "Mengde i mellomtonen: nasale og boksete resonanser.");
            F ("st_high", "Høy", 0, 100, 80, Unit::Percent, ModStabilizer, "Mengde i toppen (over ~3 kHz): skarphet og harde konsonanter.");
            F ("st_tone", "Tone", -6, 6, 0, Unit::Db, ModStabilizer, "Tilt etter stabiliseringen: ned = varmere, opp = lysere.");

            // ---- EQ
            on (ModEq, true);
            const int defType[numEqBands]   = { EqLowCut, EqLowShelf, EqBell, EqBell, EqBell, EqBell, EqHighShelf, EqHighCut };
            const float defFreq[numEqBands] = { 80, 120, 250, 500, 1500, 3500, 10000, 18000 };
            const bool defOn[numEqBands]    = { true, false, false, false, false, false, false, false };
            const juce::StringArray types = u8list ({ "Klokke", "Lav hylle", "Høy hylle", "Lavkutt", "Høykutt", "Notch" });
            const juce::StringArray slopes { "12 dB/okt", "24 dB/okt", "48 dB/okt" };
            for (int b = 1; b <= numEqBands; ++b)
            {
                const juce::String p = "eq" + juce::String (b) + "_";
                const juce::String nm = u8s ("Bånd ") + juce::String (b) + " ";
                const size_t i = (size_t) b - 1;
                ParamSpec s;
                s = {}; s.id = p + "on"; s.name = nm + u8s ("på"); s.kind = Kind::Bool; s.def = defOn[i] ? 1.0f : 0.0f; s.max = 1; s.module = ModEq; s.tip = u8s ("Slår båndet av og på."); v.push_back (s);
                s = {}; s.id = p + "type"; s.name = nm + "type"; s.kind = Kind::Choice; s.choices = types; s.def = (float) defType[i]; s.max = (float) types.size() - 1; s.module = ModEq; s.tip = u8s ("Filtertype."); v.push_back (s);
                s = {}; s.id = p + "freq"; s.name = nm + "frekvens"; s.min = 20; s.max = 20000; s.def = defFreq[i]; s.centre = 1000; s.unit = Unit::Hz; s.module = ModEq; s.tip = u8s ("Frekvens."); v.push_back (s);
                s = {}; s.id = p + "gain"; s.name = nm + "gain"; s.min = -18; s.max = 18; s.def = 0; s.unit = Unit::Db; s.module = ModEq; s.tip = u8s ("Forsterkning/demping."); v.push_back (s);
                s = {}; s.id = p + "q"; s.name = nm + "Q"; s.min = 0.1f; s.max = 18; s.def = b == 7 ? 0.7f : 1.0f; s.centre = 1.2f; s.unit = Unit::None; s.module = ModEq; s.tip = u8s ("Bredde: lav Q = bred, høy Q = smal."); v.push_back (s);
                s = {}; s.id = p + "slope"; s.name = nm + "flanke"; s.kind = Kind::Choice; s.choices = slopes; s.def = 1; s.max = 2; s.module = ModEq; s.tip = u8s ("Brattheten på lav- og høykutt."); v.push_back (s);
                s = {}; s.id = p + "dyn"; s.name = nm + "dynamisk"; s.kind = Kind::Bool; s.def = 0; s.max = 1; s.module = ModEq; s.tip = u8s ("Dynamisk: båndet virker bare når frekvensområdet går over terskelen."); v.push_back (s);
                s = {}; s.id = p + "thresh"; s.name = nm + "terskel"; s.min = -60; s.max = 0; s.def = -30; s.unit = Unit::Db; s.module = ModEq; s.tip = u8s ("Terskel for dynamisk bånd."); v.push_back (s);
                s = {}; s.id = p + "range"; s.name = nm + "dyn. gain"; s.min = -18; s.max = 18; s.def = -6; s.unit = Unit::Db; s.module = ModEq; s.tip = u8s ("Ekstra gain når båndet er over terskelen (negativ = demper toppene)."); v.push_back (s);
            }

            // ---- compressors
            auto comp = [&] (int mod, const char* p, int mode, float thr, float ratio, float att, float rel)
            {
                const juce::String pre (p);
                on (mod, false);
                ParamSpec s;
                s = {}; s.id = pre + "_mode"; s.name = u8s ("Karakter"); s.kind = Kind::Choice; s.choices = u8list ({ "Digital", "Vintage", "Optisk", "FET" }); s.def = (float) mode; s.max = 3; s.module = mod; s.tip = u8s ("Digital = ren, Vintage = VCA med farge, Optisk = myk og programavhengig, FET = rask og aggressiv."); v.push_back (s);
                auto f = [&] (const char* id, const char* name, float mn, float mx, float def, Unit u, const char* tip, float centre = 0.0f)
                { ParamSpec q; q.id = pre + id; q.name = u8s (name); q.min = mn; q.max = mx; q.def = def; q.unit = u; q.module = mod; q.tip = u8s (tip); q.centre = centre; v.push_back (q); };
                f ("_thresh", "Terskel", -60, 0, thr, Unit::Db, "Over dette nivået begynner kompresjonen.");
                f ("_ratio", "Ratio", 1, 20, ratio, Unit::Ratio, "Hvor kraftig nivå over terskelen presses ned.", 4.0f);
                f ("_attack", "Attack", 0.1f, 100, att, Unit::Ms, "Hvor raskt kompressoren griper.", 10.0f);
                f ("_release", "Release", 10, 2000, rel, Unit::Ms, "Hvor raskt den slipper.", 150.0f);
                f ("_knee", "Knee", 0, 24, 6, Unit::Db, "Myk overgang rundt terskelen.");
                f ("_makeup", "Makeup", -12, 24, 0, Unit::Db, "Ekstra nivå etter kompresjonen.");
                s = {}; s.id = pre + "_auto"; s.name = u8s ("Auto makeup"); s.kind = Kind::Bool; s.def = 1; s.max = 1; s.module = mod; s.tip = u8s ("Legger automatisk tilbake omtrent det kompresjonen tar."); v.push_back (s);
                f ("_mix", "Miks", 0, 100, 100, Unit::Percent, "Parallellkompresjon: blanding av komprimert og ukomprimert.");
                f ("_schpf", "SC HPF", 20, 500, 80, Unit::Hz, "Sidekjede-filter: bassen får ikke styre kompressoren.", 100.0f);
            };
            comp (ModComp1, "c1", 1, -20, 3.0f, 5.0f, 120.0f);

            on (ModDeEss, false);
            C ("ds_mode", "Modus", u8list ({ "Splittbånd", "Bredbånd" }), 0, ModDeEss, "Splittbånd demper bare toppen, bredbånd demper hele signalet kort.");
            F ("ds_freq", "Frekvens", 2000, 12000, 6500, Unit::Hz, ModDeEss, "Hvor s-lydene sitter (typisk 5–8 kHz).", 6000.0f);
            F ("ds_amount", "Mengde", 0, 100, 50, Unit::Percent, ModDeEss, "Hvor lett de-esseren slår til.");
            F ("ds_range", "Maks demping", 0, 24, 10, Unit::Db, ModDeEss, "Maks demping av en s-lyd.");
            B ("ds_listen", "Lytt", false, ModDeEss, "Hør bare det de-esseren reagerer på.");

            on (ModSerial, false);
            F ("sc_amount", "Mengde", 0, 100, 40, Unit::Percent, ModSerial, "Samlet kompresjon fordelt på tre trinn. Følger vokalens eget nivå.");
            F ("sc_balance", "Balanse", -100, 100, 0, Unit::Percent, ModSerial, "Mot venstre = mer jevn utjevning, mot høyre = mer kontroll på toppene.");
            F ("sc_color", "Farge", 0, 100, 30, Unit::Percent, ModSerial, "Analog farge i det midterste trinnet.");
            F ("sc_mix", "Miks", 0, 100, 100, Unit::Percent, ModSerial, "Parallellkompresjon.");
            F ("sc_out", "Utgang", -12, 12, 0, Unit::Db, ModSerial, "Justering etter automatisk makeup.");

            comp (ModComp2, "c2", 2, -24, 2.0f, 15.0f, 300.0f);

            on (ModSaturation, false);
            C ("sa_mode", "Type", u8list ({ "Tape", "Rør", "Varm", "Konsoll", "Retro", "Klipp" }), 0, ModSaturation, "Tape = myk og avrundet, Rør = like overtoner, Varm = rund, Konsoll = fremoverlent, Retro = fuzz, Klipp = hard.");
            F ("sa_drive", "Drive", 0, 24, 6, Unit::Db, ModSaturation, "Mengden metning.");
            F ("sa_tone", "Tone", -6, 6, 0, Unit::Db, ModSaturation, "Tilt etter metningen.");
            F ("sa_air", "Luft", 0, 100, 0, Unit::Percent, ModSaturation, "Exciter: nye overtoner over ~6 kHz gir glans og nærhet.");
            F ("sa_mix", "Miks", 0, 100, 100, Unit::Percent, ModSaturation, "Parallell metning.");
            F ("sa_out", "Utgang", -12, 12, 0, Unit::Db, ModSaturation, "Nivå etter metningen.");

            on (ModUnmask, false);
            F ("um_amount", "Mengde", 0, 9, 4, Unit::Db, ModUnmask, "Maks løft der vokalen maskeres av musikken.");
            F ("um_sens", "Følsomhet", 0, 100, 50, Unit::Percent, ModUnmask, "Høyere = reagerer tidligere på maskering.");

            on (ModDimension, false);
            C ("dm_mode", "Type", u8list ({ "Dobling", "Chorus", "Ensemble", "Haas" }), 0, ModDimension, "Dobling = to «tagninger», Chorus = klassisk, Ensemble = mange stemmer, Haas = bredde med kort forsinkelse.");
            F ("dm_amount", "Mengde", 0, 100, 30, Unit::Percent, ModDimension, "Nivå på effekten.");
            F ("dm_width", "Bredde", 0, 100, 80, Unit::Percent, ModDimension, "Stereobredde på effekten.");
            F ("dm_depth", "Dybde", 0, 100, 50, Unit::Percent, ModDimension, "Modulasjonsdybde / Haas-tid.");
            F ("dm_rate", "Rate", 0.05f, 5, 0.6f, Unit::Hz, ModDimension, "Modulasjonshastighet.", 0.8f);
            F ("dm_lowcut", "Lavkutt", 20, 1000, 250, Unit::Hz, ModDimension, "Holder bassen i midten.", 200.0f);

            on (ModDelay, false);
            C ("dl_mode", "Type", u8list ({ "Digital", "Tape", "Analog", "Lo-fi" }), 0, ModDelay, "Digital = ren, Tape = wow/flutter og metning, Analog = mørk BBD, Lo-fi = grov.");
            B ("dl_sync", "Synk", true, ModDelay, "Følg tempoet i Logic.");
            C ("dl_note", "Note", noteNames(), 5, ModDelay, "Notelengde når Synk er på.");
            F ("dl_time", "Tid", 20, 2000, 250, Unit::Ms, ModDelay, "Forsinkelse når Synk er av.", 300.0f);
            F ("dl_fb", "Feedback", 0, 95, 30, Unit::Percent, ModDelay, "Antall gjentakelser.");
            F ("dl_mix", "Miks", 0, 100, 15, Unit::Percent, ModDelay, "Nivå på delayen.");
            B ("dl_pingpong", "Ping-pong", true, ModDelay, "Ekkoene veksler mellom venstre og høyre.");
            F ("dl_hp", "Lavkutt", 20, 2000, 200, Unit::Hz, ModDelay, "Filter i ekkoene.", 200.0f);
            F ("dl_lp", "Høykutt", 1000, 20000, 6000, Unit::Hz, ModDelay, "Filter i ekkoene.", 5000.0f);
            F ("dl_duck", "Ducking", 0, 100, 50, Unit::Percent, ModDelay, "Delayen trekker seg unna mens det synges.");
            F ("dl_mod", "Modulasjon", 0, 100, 20, Unit::Percent, ModDelay, "Wow og flutter.");
            B ("dl_throw", "Kast", false, ModDelay, "Automatiser denne på enkeltord: ordet kastes inn i delayen.");
            B ("dl_throwonly", "Bare kast", false, ModDelay, "Delayen mottar bare det som kastes (KAST på).");

            on (ModReverb, false);
            C ("rv_algo", "Algoritme", aura::algoNames, aura::Plate, ModReverb, "Romtype.");
            F ("rv_predelay", "Predelay", 0, 250, 30, Unit::Ms, ModReverb, "Avstand før klangen kommer – holder vokalen tydelig foran.");
            F ("rv_decay", "Decay", 0.2f, 12, 1.6f, Unit::Seconds, ModReverb, "Etterklangstid.", 2.0f);
            F ("rv_size", "Størrelse", 0, 100, 50, Unit::Percent, ModReverb, "Størrelsen på rommet.");
            F ("rv_tone", "Tone", -100, 100, 0, Unit::Percent, ModReverb, "Mørk til lys klang.");
            F ("rv_lowcut", "Lavkutt", 20, 1000, 200, Unit::Hz, ModReverb, "Fjerner bass fra klangen.", 200.0f);
            F ("rv_highcut", "Høykutt", 1000, 20000, 12000, Unit::Hz, ModReverb, "Fjerner topp fra klangen.", 6000.0f);
            F ("rv_width", "Bredde", 0, 200, 100, Unit::Percent, ModReverb, "Stereobredde på klangen.");
            F ("rv_duck", "Ducking", 0, 100, 30, Unit::Percent, ModReverb, "Klangen trekker seg unna mens det synges.");
            F ("rv_mix", "Miks", 0, 100, 15, Unit::Percent, ModReverb, "Nivå på klangen.");
            B ("rv_throw", "Kast", false, ModReverb, "Automatiser denne på enkeltord: ordet kastes inn i klangen.");
            B ("rv_throwonly", "Bare kast", false, ModReverb, "Klangen mottar bare det som kastes (KAST på).");

            on (ModLimiter, true);
            F ("lm_ceiling", "Tak", -12, 0, -1, Unit::Db, ModLimiter, "Høyeste nivå ut (look-ahead limiter).");
            F ("lm_release", "Release", 10, 500, 80, Unit::Ms, ModLimiter, "Hvor raskt limiteren slipper.", 80.0f);
            return v;
        }();
        return specs;
    }

    inline const ParamSpec* findSpec (const juce::String& id)
    {
        for (auto& s : paramSpecs()) if (s.id == id) return &s;
        return nullptr;
    }

    inline juce::String onId (int module) { return juce::String (moduleInfo (module).prefix) + "_on"; }
}
