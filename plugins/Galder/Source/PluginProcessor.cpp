#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FactoryPresets.h"

using namespace galder;

//==============================================================================
GalderProcessor::GalderProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    sbaudio::setTheme (sbaudio::themes::galder());

    for (auto& s : paramSpecs())
        if (auto* p = apvts.getRawParameterValue (s.id))
            pmap.push_back ({ s.id.toRawUTF8(), p });
    std::sort (pmap.begin(), pmap.end(), [] (auto& a, auto& b) { return std::strcmp (a.first, b.first) < 0; });
    for (int m = 0; m < numModules; ++m)
        pOn[(size_t) m] = apvts.getRawParameterValue (onId (m));

    presets = std::make_unique<sbaudio::PresetManager> (apvts, "Galder", ".galderpreset", galder::factoryPresets(),
                                                        juce::Array<juce::Identifier> {});
    // The key belongs to the song, not to the preset: factory presets keep the key that is set (or the one
    // the assistant found). Presets that ask for Chromatic on purpose (robot, hard tune effects) keep it.
    presets->setFactoryAdjuster ([this] (sbaudio::PresetManager::Values& vals)
    {
        auto find = [&] (const char* id) -> float* { for (auto& [k, v] : vals) if (k == id) return &v; return nullptr; };
        auto put = [&] (const char* id, float value) { if (auto* p = find (id)) *p = value; else vals.push_back ({ id, value }); };
        const float* presetScale = find ("pt_scale");
        if (presetScale != nullptr && (int) *presetScale == galder::Chromatic) return;

        int key = -1, scale = galder::Chromatic;
        if (ip ("pt_scale") != galder::Chromatic) { key = ip ("pt_key"); scale = ip ("pt_scale"); }
        else if (assistant.hasResult())
        {
            const auto a = assistant.getResult();
            if (a.keyConfidence > 0.3f) { key = a.key; scale = a.scale; }
        }
        if (key >= 0) { put ("pt_key", (float) key); put ("pt_scale", (float) scale); return; }

        // no key known: correction works chromatically (right in any key); harmony needs a scale, so a
        // harmony preset keeps its own until a key is set
        const auto* hm = find ("hm_on");
        if (presetScale != nullptr && (hm == nullptr || *hm < 0.5f)) put ("pt_scale", (float) galder::Chromatic);
        else if (presetScale == nullptr) { put ("pt_key", (float) ip ("pt_key")); put ("pt_scale", (float) ip ("pt_scale")); }
    });
    resetChain();
    apvts.state.addListener (this);
}

GalderProcessor::~GalderProcessor()
{
    apvts.state.removeListener (this);
    cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout GalderProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> params;
    for (auto& s : paramSpecs())
    {
        switch (s.kind)
        {
            case Kind::Float:
            {
                NormalisableRange<float> r (s.min, s.max, s.step);
                if (s.centre > 0.0f) r.setSkewForCentre (s.centre);
                const auto unit = s.unit;
                auto attr = AudioParameterFloatAttributes()
                                .withStringFromValueFunction ([unit] (float v, int) { return formatValue (v, unit); })
                                .withValueFromStringFunction ([] (const String& t) { return t.retainCharacters ("-0123456789.,").replaceCharacter (',', '.').getFloatValue()
                                                                                           * (t.containsIgnoreCase ("k") ? 1000.0f : 1.0f); });
                params.push_back (std::make_unique<AudioParameterFloat> (ParameterID { s.id, 1 }, s.name, r, s.def, attr));
                break;
            }
            case Kind::Choice:
                params.push_back (std::make_unique<AudioParameterChoice> (ParameterID { s.id, 1 }, s.name, s.choices, (int) s.def));
                break;
            case Kind::Bool:
                params.push_back (std::make_unique<AudioParameterBool> (ParameterID { s.id, 1 }, s.name, s.def > 0.5f));
                break;
        }
    }
    return { params.begin(), params.end() };
}

bool GalderProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    const auto in = layouts.getMainInputChannelSet();
    // mono -> stereo too (a mono track in Logic): harmony panning, Dimension and the reverb get a stereo image
    if (in != out && ! (in == juce::AudioChannelSet::mono() && out == juce::AudioChannelSet::stereo())) return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

//==============================================================================
float GalderProcessor::v (const char* id) const noexcept
{
    auto it = std::lower_bound (pmap.begin(), pmap.end(), id, [] (const auto& e, const char* k) { return std::strcmp (e.first, k) < 0; });
    if (it != pmap.end() && std::strcmp (it->first, id) == 0) return it->second->load (std::memory_order_relaxed);
    jassertfalse;
    return 0.0f;
}

float GalderProcessor::vf (const char* fmt, int n, const char* suffix) const noexcept
{
    char buf[32];
    std::snprintf (buf, sizeof (buf), fmt, n, suffix);
    return v (buf);
}

void GalderProcessor::setParamPlain (const juce::String& id, float plain)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
        p->endChangeGesture();
    }
}

//==============================================================================
std::vector<int> GalderProcessor::getChain() const
{
    std::vector<int> c;
    for (int k = 0; k < chainLength.load(); ++k) c.push_back (chain[(size_t) k].load());
    return c;
}

void GalderProcessor::setChain (const std::vector<int>& c)
{
    // must be a permutation of the reorderable modules
    auto def = defaultChain();
    auto sorted = c;
    std::sort (sorted.begin(), sorted.end());
    std::vector<int> d = def; std::sort (d.begin(), d.end());
    const auto& use = sorted == d ? c : def;

    juce::StringArray s;
    for (auto m : use) s.add (moduleInfo (m).prefix);
    apvts.state.setProperty (chainId, s.joinIntoString (","), nullptr);
    readChainFromState();
}

void GalderProcessor::readChainFromState()
{
    std::vector<int> c;
    const auto tokens = juce::StringArray::fromTokens (apvts.state.getProperty (chainId).toString(), ",", "");
    for (auto& t : tokens)
        for (int m = 0; m < numModules; ++m)
            if (t == moduleInfo (m).prefix && isReorderable (m) && std::find (c.begin(), c.end(), m) == c.end()) c.push_back (m);
    // modules missing from an older/foreign state go to their default place at the end
    for (auto m : defaultChain()) if (std::find (c.begin(), c.end(), m) == c.end()) c.push_back (m);
    for (size_t k = 0; k < c.size(); ++k) chain[k].store (c[k]);
    chainLength.store ((int) c.size());
}

//==============================================================================
void GalderProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    maxBlock = juce::jmax (32, samplesPerBlock);

    pitch.prepare (sr, maxBlock);
    breath.prepare (sr); plosive.prepare (sr); gate.prepare (sr); level.prepare (sr);
    stabilizer.prepare (sr); eq.prepare (sr);
    comp1.prepare (sr); comp2.prepare (sr); deesser.prepare (sr); serial.prepare (sr);
    saturation.prepare (sr, maxBlock);
    unmask.prepare (sr);
    dimension.prepare (sr, maxBlock); delay.prepare (sr); reverb.prepare (sr, maxBlock);
    limiter.prepare (sr);

    for (auto& f : modFade) { f.prepare (sr, 12.0f); f.v = 0.0f; }
    tmp.setSize (2, maxBlock);
    dryBuf.setSize (2, maxBlock);
    scMono.setSize (1, maxBlock);
    captureBuf.setSize (1, maxBlock);
    for (auto& d : dryDelay) d.setMaxSamples (pitch.getLatency() + baseLatency() + 64);

    inGainS.reset (sr, 0.03); outGainS.reset (sr, 0.03); mixS.reset (sr, 0.03); widthS.reset (sr, 0.03);
    inGainS.setCurrentAndTargetValue (dbToGain (v ("in_gain")));
    outGainS.setCurrentAndTargetValue (dbToGain (v ("out_gain")));
    mixS.setCurrentAndTargetValue (v ("mix") * 0.01f);
    widthS.setCurrentAndTargetValue (v ("width") * 0.01f);

    for (auto& f : kShelf) { f.set (Biquad::HighShelf, sr, 1681.0, 0.7071, 4.0); f.reset(); }
    for (auto& f : kHp)    { f.set (Biquad::HighPass, sr, 38.0, 0.5); f.reset(); }
    lufsBlocks.fill (0.0f); lufsBlockPos = lufsCount = 0; lufsAcc = 0.0; lufsSamples = 0;

    pitchActive = b ("pt_on") || b ("hm_on");
    switchFade = 1.0f;
    currentLatency = baseLatency() + (pitchActive ? pitch.getLatency() : 0);
    setLatencySamples (currentLatency.load());
}

void GalderProcessor::handleAsyncUpdate()
{
    setLatencySamples (currentLatency.load());
}

//==============================================================================
void GalderProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    for (int start = 0; start < n; start += maxBlock)
        processChunk (buffer, start, juce::jmin (maxBlock, n - start));
}

void GalderProcessor::processChunk (juce::AudioBuffer<float>& buffer, int start, int n)
{
    auto mainIn = getBusBuffer (buffer, true, 0);
    auto mainOut = getBusBuffer (buffer, false, 0);
    const bool monoToStereo = mainIn.getNumChannels() == 1 && mainOut.getNumChannels() >= 2;
    int numCh = juce::jmin (2, mainIn.getNumChannels(), getMainBusNumOutputChannels());
    if (numCh == 0 || n <= 0) return;
    float* L = mainIn.getWritePointer (0, start);
    float* R = numCh > 1 ? mainIn.getWritePointer (1, start) : nullptr;

    // ---- sidechain (music) as mono
    const float* side = nullptr;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        if (sc.getNumChannels() > 0)
        {
            auto* m = scMono.getWritePointer (0);
            float e = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                float s = 0.0f;
                for (int c = 0; c < sc.getNumChannels(); ++c) s += sc.getReadPointer (c, start)[i];
                m[i] = s / (float) sc.getNumChannels();
                e += m[i] * m[i];
            }
            if (e > 1.0e-8f * (float) n) side = m;
        }
    }
    sidechainActive.store (side != nullptr, std::memory_order_relaxed);

    // mono in, stereo out: the second output channel may share its buffer with the sidechain, which has
    // been read above; from here on the chain runs in stereo on the output channels
    if (monoToStereo)
    {
        mainOut.copyFrom (1, start, mainOut, 0, start, n);
        L = mainOut.getWritePointer (0, start);
        R = mainOut.getWritePointer (1, start);
        numCh = 2;
    }

    // ---- input: meters, assistant capture (raw), dry copy, input gain
    {
        auto* cap = captureBuf.getWritePointer (0);
        float pk = 0.0f, sq = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
            cap[i] = x;
            pk = std::max (pk, std::abs (x)); sq += x * x;
        }
        inPeakDb.store (gainToDb (pk), std::memory_order_relaxed);
        inRmsDb.store (powToDb (sq / (float) n), std::memory_order_relaxed);
        assistant.capture (cap, side, n);
        dryBuf.copyFrom (0, 0, L, n);
        if (R != nullptr) dryBuf.copyFrom (1, 0, R, n);

        inGainS.setTargetValue (dbToGain (v ("in_gain")));
        for (int i = 0; i < n; ++i)
        {
            const float g = inGainS.getNextValue();
            L[i] *= g; if (R != nullptr) R[i] *= g;
        }
    }
    {
        // input spectrum after the input gain
        float* cap = captureBuf.getWritePointer (0);
        for (int i = 0; i < n; ++i) cap[i] = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
        inRing.push (cap, n);
    }

    // ---- pitch stage on/off (changes the latency)
    const bool wantPitch = b ("pt_on") || b ("hm_on");
    if (wantPitch != pitchActive)
    {
        pitchActive = wantPitch;
        if (pitchActive) pitch.reset();
        switchFade = 0.0f;
        currentLatency = baseLatency() + (pitchActive ? pitch.getLatency() : 0);
        triggerAsyncUpdate();
    }

    double bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bp = pos->getBpm()) bpm = *bp;

    // ---- the chain
    auto runFaded = [&] (int m, auto&& fn)
    {
        auto& f = modFade[(size_t) m];
        const bool on = isModuleOn (m);
        if (f.silent (on)) return;
        if (f.full (on)) { fn(); return; }
        tmp.copyFrom (0, 0, L, n);
        if (R != nullptr) tmp.copyFrom (1, 0, R, n);
        fn();
        for (int i = 0; i < n; ++i)
        {
            const float w = f.next (on);
            L[i] = tmp.getSample (0, i) + w * (L[i] - tmp.getSample (0, i));
            if (R != nullptr) R[i] = tmp.getSample (1, i) + w * (R[i] - tmp.getSample (1, i));
        }
    };

    const int len = chainLength.load();
    for (int k = 0; k < len; ++k)
    {
        const int m = chain[(size_t) k].load (std::memory_order_relaxed);
        switch (m)
        {
            case ModPitch:
            {
                if (! pitchActive) break;
                PitchParams p;
                p.pitchOn = b ("pt_on"); p.harmOn = b ("hm_on");
                p.key = ip ("pt_key"); p.scale = ip ("pt_scale");
                p.amount = v ("pt_amount") * 0.01f; p.speedMs = v ("pt_speed"); p.humanize = v ("pt_human") * 0.01f;
                p.vibrato = v ("pt_vibrato") * 0.01f; p.shift = v ("pt_shift"); p.formant = v ("pt_formant"); p.mix = v ("pt_mix") * 0.01f;
                p.harmLevelDb = v ("hm_level"); p.harmHuman = v ("hm_human") * 0.01f;
                for (int h = 0; h < 4; ++h)
                {
                    auto& vo = p.voices[(size_t) h];
                    vo.on = vf ("hm%d_%s", h + 1, "on") > 0.5f;
                    vo.interval = (int) std::lround (vf ("hm%d_%s", h + 1, "int"));
                    vo.gainDb = vf ("hm%d_%s", h + 1, "gain");
                    vo.pan = vf ("hm%d_%s", h + 1, "pan") * 0.01f;
                    vo.formant = vf ("hm%d_%s", h + 1, "formant");
                }
                pitch.process (L, R, n, p);
                break;
            }
            case ModBreath:
                runFaded (m, [&] { breath.process (L, R, n, { v ("br_reduce"), v ("br_sens") * 0.01f }); });
                break;
            case ModPlosive:
                runFaded (m, [&] { plosive.process (L, R, n, { v ("pl_sens") * 0.01f, v ("pl_freq"), v ("pl_reduce") }); });
                break;
            case ModGate:
                runFaded (m, [&] { gate.process (L, R, n, { v ("gt_thresh"), v ("gt_range"), v ("gt_attack"), v ("gt_hold"), v ("gt_release") }); });
                break;
            case ModLevel:
                runFaded (m, [&] { level.process (L, R, n, { v ("lv_target"), v ("lv_range"), v ("lv_speed") }); });
                break;
            case ModStabilizer:
                runFaded (m, [&] {
                    stabilizer.process (L, R, n, { v ("st_amount") * 0.01f, v ("st_speed") * 0.01f, v ("st_select") * 0.01f,
                                                   v ("st_low") * 0.01f, v ("st_mid") * 0.01f, v ("st_high") * 0.01f, v ("st_tone") });
                });
                break;
            case ModEq:
                runFaded (m, [&] {
                    EqParams p;
                    for (int bnd = 0; bnd < numEqBands; ++bnd)
                    {
                        auto& e = p.bands[(size_t) bnd];
                        e.on = vf ("eq%d_%s", bnd + 1, "on") > 0.5f;
                        e.type = (int) std::lround (vf ("eq%d_%s", bnd + 1, "type"));
                        e.freq = vf ("eq%d_%s", bnd + 1, "freq");
                        e.gainDb = vf ("eq%d_%s", bnd + 1, "gain");
                        e.q = vf ("eq%d_%s", bnd + 1, "q");
                        e.slope = (int) std::lround (vf ("eq%d_%s", bnd + 1, "slope"));
                        e.dyn = vf ("eq%d_%s", bnd + 1, "dyn") > 0.5f;
                        e.threshDb = vf ("eq%d_%s", bnd + 1, "thresh");
                        e.rangeDb = vf ("eq%d_%s", bnd + 1, "range");
                    }
                    eq.process (L, R, n, p);
                });
                break;
            case ModComp1:
            case ModComp2:
            {
                const char* pre = m == ModComp1 ? "c1" : "c2";
                auto cv = [&] (const char* suffix) { char buf[24]; std::snprintf (buf, sizeof (buf), "%s_%s", pre, suffix); return v (buf); };
                CompParams p;
                p.mode = (int) std::lround (cv ("mode")); p.threshDb = cv ("thresh"); p.ratio = cv ("ratio");
                p.attackMs = cv ("attack"); p.releaseMs = cv ("release"); p.kneeDb = cv ("knee"); p.makeupDb = cv ("makeup");
                p.autoMakeup = cv ("auto") > 0.5f; p.mix = cv ("mix") * 0.01f; p.scHpfHz = cv ("schpf");
                auto& c = m == ModComp1 ? comp1 : comp2;
                runFaded (m, [&] { c.process (L, R, n, p); });
                break;
            }
            case ModDeEss:
                runFaded (m, [&] { deesser.process (L, R, n, { ip ("ds_mode"), v ("ds_freq"), v ("ds_amount") * 0.01f, v ("ds_range"), b ("ds_listen") }); });
                break;
            case ModSerial:
                runFaded (m, [&] { serial.process (L, R, n, { v ("sc_amount") * 0.01f, v ("sc_balance") * 0.01f, v ("sc_color") * 0.01f,
                                                              v ("sc_mix") * 0.01f, v ("sc_out") }); });
                break;
            case ModSaturation:
                saturation.process (L, R, n, isModuleOn (m), { ip ("sa_mode"), v ("sa_drive"), v ("sa_tone"), v ("sa_mix") * 0.01f,
                                                                v ("sa_air") * 0.01f, v ("sa_out") });
                break;
            case ModUnmask:
                runFaded (m, [&] { unmask.process (L, R, side, n, { v ("um_amount"), v ("um_sens") * 0.01f }); });
                break;
            case ModDimension:
                dimension.process (L, R, n, isModuleOn (m), { ip ("dm_mode"), v ("dm_amount") * 0.01f, v ("dm_width") * 0.01f,
                                                              v ("dm_depth") * 0.01f, v ("dm_rate"), v ("dm_lowcut") });
                break;
            case ModDelay:
            {
                DelayParams p;
                p.mode = ip ("dl_mode"); p.sync = b ("dl_sync"); p.note = ip ("dl_note"); p.timeMs = v ("dl_time");
                p.feedback = v ("dl_fb") * 0.01f; p.mix = v ("dl_mix") * 0.01f; p.pingPong = b ("dl_pingpong");
                p.hpHz = v ("dl_hp"); p.lpHz = v ("dl_lp"); p.duck = v ("dl_duck") * 0.01f; p.mod = v ("dl_mod") * 0.01f;
                p.throwOn = b ("dl_throw"); p.throwOnly = b ("dl_throwonly");
                delay.process (L, R, n, isModuleOn (m), p, bpm);
                break;
            }
            case ModReverb:
            {
                ReverbParams p;
                p.algo = ip ("rv_algo"); p.preDelayMs = v ("rv_predelay"); p.decayS = v ("rv_decay"); p.size = v ("rv_size") * 0.01f;
                p.tone = v ("rv_tone") * 0.01f; p.lowCutHz = v ("rv_lowcut"); p.highCutHz = v ("rv_highcut");
                p.width = v ("rv_width") * 0.01f; p.duck = v ("rv_duck") * 0.01f; p.mix = v ("rv_mix") * 0.01f;
                p.throwOn = b ("rv_throw"); p.throwOnly = b ("rv_throwonly");
                reverb.process (L, R, n, isModuleOn (m), p);
                break;
            }
            default: break;
        }
    }

    // ---- output stage: limiter (always, constant latency), width, gain, global mix
    limiter.process (L, R, n, { isModuleOn (ModLimiter), v ("lm_ceiling"), v ("lm_release") });

    widthS.setTargetValue (v ("width") * 0.01f);
    outGainS.setTargetValue (dbToGain (v ("out_gain")));
    mixS.setTargetValue (v ("mix") * 0.01f);
    const int lat = currentLatency.load();
    float pk = 0.0f, sq = 0.0f;
    auto* cap = captureBuf.getWritePointer (0);
    for (int s = 0; s < n; ++s)
    {
        float l = L[s], r = R != nullptr ? R[s] : l;
        const float w = widthS.getNextValue();
        if (R != nullptr)
        {
            const float mid = 0.5f * (l + r), sd = 0.5f * (l - r) * w;
            l = mid + sd; r = mid - sd;
        }
        const float og = outGainS.getNextValue();
        l *= og; r *= og;

        // dry signal delayed by the latency, for the global mix
        dryDelay[0].push (dryBuf.getSample (0, s));
        dryDelay[1].push (numCh > 1 ? dryBuf.getSample (1, s) : dryBuf.getSample (0, s));
        const float mx = mixS.getNextValue();
        if (mx < 0.9999f)
        {
            l = dryDelay[0].at (lat) + mx * (l - dryDelay[0].at (lat));
            r = dryDelay[1].at (lat) + mx * (r - dryDelay[1].at (lat));
        }
        if (switchFade < 1.0f) { l *= switchFade; r *= switchFade; switchFade = std::min (1.0f, switchFade + 1.0f / (float) (sr * 0.02)); }

        L[s] = l; if (R != nullptr) R[s] = r;
        const float mono = R != nullptr ? 0.5f * (l + r) : l;
        cap[s] = mono;
        pk = std::max ({ pk, std::abs (l), std::abs (r) });
        sq += mono * mono;

        // loudness (K-weighted, 100 ms blocks)
        const float kl = kHp[0].process (kShelf[0].process (l));
        const float kr = R != nullptr ? kHp[1].process (kShelf[1].process (r)) : 0.0f;
        lufsAcc += (double) kl * kl + (double) kr * kr;
        if (++lufsSamples >= (int) (sr * 0.1))
        {
            lufsBlocks[(size_t) lufsBlockPos] = (float) (lufsAcc / lufsSamples);
            lufsBlockPos = (lufsBlockPos + 1) % (int) lufsBlocks.size();
            lufsCount = std::min (lufsCount + 1, (int) lufsBlocks.size());
            lufsAcc = 0.0; lufsSamples = 0;
            double mom = 0, st = 0;
            for (int q = 0; q < lufsCount; ++q)
            {
                const float e = lufsBlocks[(size_t) ((lufsBlockPos - 1 - q + 30) % 30)];
                st += e; if (q < 4) mom += e;
            }
            lufsShort.store ((float) (-0.691 + 10.0 * std::log10 (std::max (1.0e-12, st / lufsCount))), std::memory_order_relaxed);
            lufsMomentary.store ((float) (-0.691 + 10.0 * std::log10 (std::max (1.0e-12, mom / std::min (4, lufsCount)))), std::memory_order_relaxed);
        }
    }
    outRing.push (cap, n);
    outPeakDb.store (gainToDb (pk), std::memory_order_relaxed);
    outRmsDb.store (powToDb (sq / (float) n), std::memory_order_relaxed);

    // other output channels (if any): silence
    for (int c = numCh; c < mainOut.getNumChannels(); ++c) mainOut.clear (c, start, n);
}

//==============================================================================
void GalderProcessor::startAssistant()
{
    assistant.startListening (sr);
}

Suggestion GalderProcessor::makeSuggestion() const
{
    return suggest (assistant.getResult(), (int) std::lround (v ("as_style")), v ("as_intensity") * 0.01f, (int) std::lround (v ("as_space")));
}

void GalderProcessor::applySuggestion (const Suggestion& s)
{
    undoState = apvts.copyState();
    for (auto& [id, val] : s.values) setParamPlain (id, val);
}

void GalderProcessor::undoAssistant()
{
    if (! undoState.isValid()) return;
    // keep the assistant's own settings
    const float style = v ("as_style"), inten = v ("as_intensity"), space = v ("as_space");
    apvts.replaceState (undoState.createCopy());
    undoState = {};
    setParamPlain ("as_style", style); setParamPlain ("as_intensity", inten); setParamPlain ("as_space", space);
}

//==============================================================================
int GalderProcessor::getNumPrograms()                      { return juce::jmax (1, presets->getNumFactoryPresets()); }
const juce::String GalderProcessor::getProgramName (int i) { return presets->getFactoryPresetName (i); }

void GalderProcessor::setCurrentProgram (int i)
{
    if (! juce::isPositiveAndBelow (i, presets->getNumFactoryPresets())) return;
    currentProgram = i;
    presets->loadFactoryPreset (i);
}

void GalderProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void GalderProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            sbaudio::PresetManager::addMissingDefaults (apvts, tree);
            apvts.replaceState (tree);
            readChainFromState();
        }
}

juce::AudioProcessorEditor* GalderProcessor::createEditor() { return new GalderEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GalderProcessor(); }
