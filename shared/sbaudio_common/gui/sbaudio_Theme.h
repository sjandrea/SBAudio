#pragma once

/*  Per-plugin visual themes.

    Each plugin is its own binary (hidden symbols), so the theme is process-wide state for that
    plugin only. Call sbaudio::setTheme (sbaudio::themes::xxx()) in the processor constructor –
    before any editor or LookAndFeel exists. It also updates sbaudio::colours, so existing code that
    paints with colours::panel etc. follows the theme.

    Plugins that never call setTheme keep the original flat look (Theme{} = classic). */
namespace sbaudio
{
    enum class KnobStyle { Classic, Halo, Bakelite, Led, Instrument, Glass, Knurled, Stone, Console, Machined, Wood, Precise, Slim };
    enum class Motif { None, Arches, Tubes, Aurora, Radar, Prism, Sparks, Water, Plate, Mountains, Clean, Delta, Voice };

    struct Theme
    {
        juce::Colour bg { 0xff0f1115 }, panel { 0xff181b21 }, panelEdge { 0xff262a33 }, well { 0xff0b0d10 },
                     text { 0xffc9ced6 }, textDim { 0xff6d7480 }, accent { 0xff3fd0c9 }, accent2 { 0xffffa53d };
        KnobStyle knob = KnobStyle::Classic;
        Motif motif = Motif::None;
        bool depth = false;        // raised panels, inset displays, keycap buttons
        float panelAlpha = 1.0f;   // < 1 lets the background motif shine faintly through the panels
    };

    const Theme& theme();
    void setTheme (const Theme&);

    namespace themes
    {
        Theme aura();      // cathedral: indigo + violet, glass halo knobs, receding arches
        Theme optoTube();  // tube room: walnut + cream + amber, bakelite chicken-head knobs, glowing tubes
        Theme nordlys();   // northern lights: night sky + green/violet, LED-ring knobs, aurora over mountains
        Theme voxPilot();  // cockpit: navy + orange/cyan, instrument knobs, radar
        Theme prismEq();   // prism: black + spectrum, glass knobs, light through a prism
        Theme ember();     // embers: charcoal + orange, knurled metal, rising sparks
        Theme foss();      // waterfall: slate blue + glacier, stone knobs, falling water
        Theme voxHeat();   // console: grey-green metal + red, console pointer knobs, screwed plate
        Theme domina();    // gold: black + gold, machined aluminium (keeps its painting)
        Theme stressulf(); // wolf: black + red, knurled metal (keeps its wolf image)
        Theme dovregubben(); // Dovre: moss + brass, wooden knobs, mountains and tape reels
        Theme renske();    // clean: slate + mint, precise matte knobs, clean spectrum and sparkle
        Theme delta();     // river delta: teal + sand, slim knobs, a river splitting in six
        Theme galder();    // chant: dark plum + honey gold, halo knobs, a voice's waveform with rings of sound
    }

    /** Full background: base gradient, the theme's motif and a vignette (cached per size). */
    void drawBackground (juce::Graphics&, juce::Rectangle<float> area);
    /** Raised panel with drop shadow, top light and bevel (flat panel for the classic theme). */
    void drawPanel (juce::Graphics&, juce::Rectangle<float>, float radius = 6.0f);
    /** Inset display well with inner shadow. */
    void drawWell (juce::Graphics&, juce::Rectangle<float>, float radius = 6.0f);
    /** Top bar behind the title and preset bar. */
    void drawTopBar (juce::Graphics&, juce::Rectangle<float>);
}
