#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"
#include <cmath>

const char* const SqrtErrorProcessor::prefix[err::kNumLanes] = { "sig", "shuf", "rep", "spin", "skip", "hang", "scr", "cod", "data" };

namespace
{
using APF = juce::AudioParameterFloat;
using APC = juce::AudioParameterChoice;
using APB = juce::AudioParameterBool;
using Range = juce::NormalisableRange<float>;

juce::AudioParameterFloatAttributes fmt (int decimals, const char* suffix = "")
{
    const juce::String sfx (suffix);
    return juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([decimals, sfx] (float v, int) { return decimals == 0 ? juce::String (juce::roundToInt (v)) + sfx : juce::String (v, decimals) + sfx; })
        .withValueFromStringFunction ([] (const juce::String& t) { return t.retainCharacters ("-0123456789.").getFloatValue(); });
}

juce::AudioParameterFloatAttributes hertz()
{
    return juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int) { return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " k" : juce::String (juce::roundToInt (v)); })
        .withValueFromStringFunction ([] (const juce::String& t) { return t.retainCharacters ("0123456789.").getFloatValue() * (t.containsIgnoreCase ("k") ? 1000.0f : 1.0f); });
}

Range skewed (float lo, float hi, float centre)
{
    Range r (lo, hi, 0.0f);
    r.setSkewForCentre (centre);
    return r;
}

juce::StringArray divs (const char* first = nullptr)
{
    juce::StringArray s;
    if (first != nullptr) s.add (first);
    for (int i = 0; i < err::kNumDivs; ++i) s.add (err::divName (i));
    return s;
}

constexpr double shuffleRanges[] { 0.5, 1.0, 2.0, 4.0, 8.0 };
constexpr double genLengths[] { 0.5, 1.0, 2.0, 4.0, 8.0 };
constexpr int chains[] { 1, 2, 4, 8 };
constexpr int locks[] { 0, 1, 2, 4, 8 };
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout SqrtErrorProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto id = [] (const juce::String& s) { return juce::ParameterID { s, 1 }; };
    auto percent = [&] (const char* i, const char* name, float def) { l.add (std::make_unique<APF> (id (i), name, Range (0.0f, 100.0f, 0.1f), def, fmt (0, "%"))); };
    auto bipolar = [&] (const char* i, const char* name) { l.add (std::make_unique<APF> (id (i), name, Range (-100.0f, 100.0f, 0.1f), 0.0f, fmt (0, "%"))); };
    auto choice = [&] (const char* i, const char* name, juce::StringArray items, int def) { l.add (std::make_unique<APC> (id (i), name, items, def)); };
    auto whole = [&] (const char* i, const char* name, float lo, float hi, float def, const char* sfx = "") { l.add (std::make_unique<APF> (id (i), name, Range (lo, hi, 1.0f), def, fmt (0, sfx))); };

    // sequence
    choice ("pattern", "Pattern", { "A", "B", "C", "D", "E", "F", "G", "H" }, 0);
    choice ("chain", "Chain", { "Off", "2", "4", "8" }, 0);
    choice ("seq_rate", "Step length", divs(), 6);
    whole ("seq_steps", "Steps", 1.0f, 32.0f, 16.0f);
    percent ("swing", "Swing", 0.0f);
    percent ("errors", "Random errors", 0.0f);
    choice ("lock", "Lock", { "Off", "1x", "2x", "4x", "8x" }, 0);
    whole ("seed", "Seed", 0.0f, 999.0f, 1.0f);

    // disc
    l.add (std::make_unique<APF> (id ("radius"), "Laser radius", Range (25.0f, 58.0f, 0.1f), 40.0f, fmt (0, " mm")));
    choice ("rev_sync", "Turn sync", divs ("Free"), 0);
    l.add (std::make_unique<APF> (id ("click"), "Click", skewed (0.0f, 30.0f, 4.0f), 2.0f, fmt (1, " ms")));

    // lanes
    choice ("sig_mode", "Signal mode", { "Click", "Sine", "Noise", "Pulse", "Stream", "Mixed" }, 0);
    choice ("sig_rate", "Signal rate", divs ("Once"), 0);
    l.add (std::make_unique<APF> (id ("sig_pitch"), "Signal pitch", skewed (20.0f, 18000.0f, 1000.0f), 8000.0f, hertz()));
    l.add (std::make_unique<APF> (id ("sig_length"), "Signal length", skewed (0.1f, 1000.0f, 30.0f), 20.0f,
                                  juce::AudioParameterFloatAttributes()
                                      .withStringFromValueFunction ([] (float v, int) { return v >= 999.0f ? juce::String ("Hold") : juce::String (v, v < 10.0f ? 1 : 0) + " ms"; })
                                      .withValueFromStringFunction ([] (const juce::String& t) { return t.containsIgnoreCase ("hold") ? 1000.0f : t.retainCharacters ("0123456789.").getFloatValue(); })));
    l.add (std::make_unique<APF> (id ("sig_level"), "Signal level", Range (-40.0f, 0.0f, 0.1f), -9.0f, fmt (0, " dB")));

    choice ("shuf_slice", "Shuffle slice", divs(), 4);
    choice ("shuf_range", "Shuffle range", { "1/8", "1/4", "1/2", "1 bar", "2 bars" }, 3);
    percent ("shuf_reverse", "Shuffle reverse", 20.0f);
    percent ("shuf_octave", "Shuffle octave", 0.0f);

    choice ("rep_size", "Repeat size", divs(), 6);
    bipolar ("rep_accel", "Repeat accel");
    l.add (std::make_unique<APF> (id ("rep_pitch"), "Repeat pitch", Range (-12.0f, 12.0f, 0.01f), 0.0f, fmt (1, " st")));
    percent ("rep_decay", "Repeat decay", 0.0f);

    choice ("spin_mode", "Spin mode", { "Stop", "Start", "Back", "Half", "Wobble" }, 0);
    choice ("spin_time", "Spin time", divs(), 2);
    percent ("spin_wobble", "Spin wobble", 0.0f);

    whole ("skip_tracks", "Skip tracks", 1.0f, 8.0f, 1.0f);
    percent ("skip_drift", "Skip drift", 15.0f);
    l.add (std::make_unique<APF> (id ("skip_seek"), "Skip seek", Range (0.0f, 80.0f, 0.1f), 4.0f, fmt (0, " ms")));

    choice ("hang_buffer", "Hang buffer", { "64", "128", "256", "512", "1024", "2048", "4096", "8192" }, 3);
    percent ("hang_scan", "Hang scan", 0.0f);
    percent ("hang_crackle", "Hang crackle", 0.0f);
    l.add (std::make_unique<APF> (id ("hang_spread"), "Hang spread", Range (0.0f, 100.0f, 0.1f), 0.0f, fmt (0, " ct")));

    choice ("scr_conceal", "Scratch conceal", { "Interp", "Hold", "Mute", "None" }, 0);
    l.add (std::make_unique<APF> (id ("scr_damage"), "Scratch damage", Range (0.0f, 40.0f, 0.1f), 12.0f, fmt (1, " mm")));
    whole ("scr_hits", "Scratches", 1.0f, 16.0f, 2.0f);
    percent ("scr_dirt", "Dirt", 10.0f);

    l.add (std::make_unique<APF> (id ("cod_kbps"), "Codec bitrate", skewed (8.0f, 256.0f, 48.0f), 24.0f, fmt (0, " k")));
    choice ("cod_frame", "Codec frame", { "64", "128", "256", "512" }, 3);
    percent ("cod_loss", "Codec loss", 15.0f);
    percent ("cod_garble", "Codec garble", 0.0f);

    choice ("data_mode", "Data mode", { "Crush", "Bit flip", "Overflow", "Endian", "Mu-law", "XOR" }, 0);
    l.add (std::make_unique<APF> (id ("data_bits"), "Data bits", Range (1.0f, 16.0f, 0.1f), 6.0f, fmt (1)));
    l.add (std::make_unique<APF> (id ("data_rate"), "Data rate", skewed (300.0f, 44100.0f, 6000.0f), 11025.0f, hertz()));
    percent ("data_errors", "Data errors", 25.0f);

    for (int lane = 0; lane < err::kNumLanes; ++lane)
    {
        const juce::String pre (prefix[lane]), name (err::laneName (lane));
        l.add (std::make_unique<APF> (id (pre + "_chance"), name + " chance", Range (0.0f, 100.0f, 0.1f), 100.0f, fmt (0, "%")));
        l.add (std::make_unique<APB> (id (pre + "_on"), name + " on", true));
        l.add (std::make_unique<APB> (id (pre + "_trig"), name + " trigger", false));
    }

    // generations and output
    percent ("gen_amount", "Generations", 0.0f);
    choice ("gen_len", "Generation length", { "1/8", "1/4", "1/2", "1 bar", "2 bars" }, 3);
    choice ("listen", "Listen", { "All", "Errors" }, 0);
    l.add (std::make_unique<APF> (id ("lowcut"), "Low cut", skewed (20.0f, 2000.0f, 200.0f), 20.0f, hertz()));
    l.add (std::make_unique<APF> (id ("highcut"), "High cut", skewed (300.0f, 20000.0f, 4000.0f), 20000.0f, hertz()));
    l.add (std::make_unique<APF> (id ("width"), "Width", Range (0.0f, 200.0f, 0.1f), 100.0f, fmt (0, "%")));
    percent ("mix", "Mix", 100.0f);
    l.add (std::make_unique<APF> (id ("out"), "Output", Range (-24.0f, 12.0f, 0.1f), 0.0f, fmt (1, " dB")));
    return l;
}

SqrtErrorProcessor::SqrtErrorProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SQRTERROR", createLayout())
{
    for (auto& r : presets()[0].rows) engine.patterns.setLane (r.pattern, r.lane, r.cells);
    undoState = snapshot();
}

bool SqrtErrorProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void SqrtErrorProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.setParams (readParams());
    engine.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (engine.latencySamples());
    scratchBuffer.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);
}

err::Params SqrtErrorProcessor::readParams() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    auto pct = [&] (const char* id) { return v (id) * 0.01f; };
    auto beats = [&] (const char* id) { return err::divBeats ((int) v (id)); };
    static const juce::StringArray chance = [] { juce::StringArray s; for (auto* p : prefix) s.add (juce::String (p) + "_chance"); return s; }();
    static const juce::StringArray on = [] { juce::StringArray s; for (auto* p : prefix) s.add (juce::String (p) + "_on"); return s; }();
    static const juce::StringArray trig = [] { juce::StringArray s; for (auto* p : prefix) s.add (juce::String (p) + "_trig"); return s; }();

    err::Params p;
    p.stepBeats = beats ("seq_rate");
    p.steps = juce::jlimit (1, err::kMaxSteps, juce::roundToInt (v ("seq_steps")));
    p.swing = pct ("swing");
    p.pattern = (int) v ("pattern");
    p.chain = chains[(int) v ("chain")];
    p.errors = pct ("errors");
    p.lock = locks[(int) v ("lock")];
    p.seed = juce::roundToInt (v ("seed"));
    for (int i = 0; i < err::kNumLanes; ++i)
    {
        p.chance[i] = pct (chance[i].toRawUTF8());
        p.on[i] = v (on[i].toRawUTF8()) > 0.5f;
        p.trig[i] = v (trig[i].toRawUTF8()) > 0.5f;
    }
    p.radius = v ("radius");
    const int sync = (int) v ("rev_sync");
    p.revBeats = sync == 0 ? 0.0 : err::divBeats (sync - 1);
    p.click = v ("click");

    p.sigMode = (err::SignalMode) (int) v ("sig_mode");
    p.sigRate = (int) v ("sig_rate") == 0 ? 0.0 : err::divBeats ((int) v ("sig_rate") - 1);
    p.sigPitch = v ("sig_pitch");
    p.sigLength = v ("sig_length");
    p.sigLevel = juce::Decibels::decibelsToGain (v ("sig_level"));
    p.shufSlice = beats ("shuf_slice");
    p.shufRange = shuffleRanges[(int) v ("shuf_range")];
    p.shufReverse = pct ("shuf_reverse");
    p.shufOctave = pct ("shuf_octave");
    p.repSize = beats ("rep_size");
    p.repAccel = pct ("rep_accel");
    p.repPitch = v ("rep_pitch");
    p.repDecay = pct ("rep_decay");
    p.spinMode = (err::SpinMode) (int) v ("spin_mode");
    p.spinTime = beats ("spin_time");
    p.spinWobble = pct ("spin_wobble");
    p.skipTracks = juce::roundToInt (v ("skip_tracks"));
    p.skipDrift = pct ("skip_drift");
    p.skipSeek = v ("skip_seek");
    p.hangBuffer = 64 << (int) v ("hang_buffer");
    p.hangScan = pct ("hang_scan");
    p.hangCrackle = pct ("hang_crackle");
    p.hangSpread = v ("hang_spread");
    p.conceal = (err::Conceal) (int) v ("scr_conceal");
    p.scrDamage = v ("scr_damage");
    p.scrHits = juce::roundToInt (v ("scr_hits"));
    p.scrDirt = pct ("scr_dirt");
    p.codKbps = v ("cod_kbps");
    p.codFrame = 64 << (int) v ("cod_frame");
    p.codLoss = pct ("cod_loss");
    p.codGarble = pct ("cod_garble");
    p.dataMode = (err::DataMode) (int) v ("data_mode");
    p.dataBits = v ("data_bits");
    p.dataRate = v ("data_rate");
    p.dataErrors = pct ("data_errors");

    p.genAmount = pct ("gen_amount");
    p.genBeats = genLengths[(int) v ("gen_len")];
    p.errorsOnly = v ("listen") > 0.5f;
    p.lowCut = v ("lowcut");
    p.highCut = v ("highcut");
    p.width = pct ("width");
    p.mix = pct ("mix");
    p.outGain = juce::Decibels::decibelsToGain (v ("out"));
    return p;
}

void SqrtErrorProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) { run (b, m, false); }
void SqrtErrorProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) { run (b, m, true); }

void SqrtErrorProcessor::run (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool bypassed)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int ins = getTotalNumInputChannels(), outs = getTotalNumOutputChannels();
    if (n == 0 || outs == 0) return;
    if ((int) scratchBuffer.size() < n) scratchBuffer.resize ((size_t) n);   // only if the host lied about the block size

    auto p = readParams();
    if (p.pattern != lastPatternParam) { lastPatternParam = p.pattern; midiPattern.store (-1); }
    if (bypassed) { p.mix = 0.0f; p.outGain = 1.0f; }   // still delayed, so the track stays in time

    err::HostTime t;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm()) t.bpm = *bpm;
            if (auto ppq = pos->getPpqPosition()) { t.ppq = *ppq; t.playing = pos->getIsPlaying(); }
        }

    float* left = buffer.getWritePointer (0);
    float* right = scratchBuffer.data();
    if (outs > 1) right = buffer.getWritePointer (1);
    if (ins < 2 || outs < 2) juce::FloatVectorOperations::copy (right, buffer.getReadPointer (ins > 1 ? 1 : 0), n);

    const double sr = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    auto runTo = [&] (int from, int to)
    {
        if (to <= from) return;
        const int mp = midiPattern.load();
        if (mp >= 0) p.pattern = mp;
        engine.setParams (p);
        auto tt = t;
        tt.ppq = t.ppq + from / sr * juce::jlimit (20.0, 400.0, t.bpm) / 60.0;
        engine.process (left + from, right + from, to - from, tt);
    };

    int pos = 0;
    for (const auto meta : midi)
    {
        const int s = juce::jlimit (0, n, meta.samplePosition);
        runTo (pos, s);
        pos = juce::jmax (pos, s);
        const auto m = meta.getMessage();
        const int note = m.getNoteNumber();
        if (m.isNoteOn())
        {
            if (note >= 36 && note < 36 + err::kNumLanes) engine.hold (note - 36, true, m.getFloatVelocity());
            else if (note >= 48 && note < 48 + err::kNumPatterns) midiPattern.store (note - 48);
        }
        else if (m.isNoteOff())
        {
            if (note >= 36 && note < 36 + err::kNumLanes) engine.hold (note - 36, false);
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.releaseAll();
    }
    runTo (pos, n);

    if (outs == 1)
        for (int i = 0; i < n; ++i) left[i] = 0.5f * (left[i] + right[i]);
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
}

// ---- programs ---------------------------------------------------------------------------

juce::StringArray SqrtErrorProcessor::programNames()
{
    juce::StringArray s;
    for (auto& p : presets()) s.add (p.name);
    return s;
}

int SqrtErrorProcessor::getNumPrograms() { return (int) presets().size(); }

const juce::String SqrtErrorProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, getNumPrograms()) ? juce::String (presets()[(size_t) index].name) : juce::String();
}

void SqrtErrorProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms())) return;
    program = index;
    const auto& preset = presets()[(size_t) index];
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            float norm = rp->getDefaultValue();
            for (auto& kv : preset.values)
                if (rp->getParameterID() == kv.first) norm = rp->convertTo0to1 (kv.second);
            rp->setValueNotifyingHost (norm);
        }
    engine.patterns.clear();
    for (auto& r : preset.rows) engine.patterns.setLane (r.pattern, r.lane, r.cells);
    midiPattern.store (-1);
    patternEdited();
}

// ---- patterns ---------------------------------------------------------------------------

int SqrtErrorProcessor::shownPattern() const
{
    const int m = midiPattern.load();
    return m >= 0 ? m : (int) paramValue ("pattern");
}

void SqrtErrorProcessor::selectPattern (int index)
{
    midiPattern.store (-1);
    auto& p = param ("pattern");
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 ((float) index));
    p.endChangeGesture();
}

void SqrtErrorProcessor::patternEdited() { updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }

SqrtErrorProcessor::Snapshot SqrtErrorProcessor::snapshot() const
{
    Snapshot s;
    for (auto* p : getParameters()) s.values.push_back (p->getValue());
    s.cells = patternsToText();
    return s;
}

void SqrtErrorProcessor::restore (const Snapshot& s)
{
    const auto& all = getParameters();
    for (int i = 0; i < all.size() && i < (int) s.values.size(); ++i)
        if (! juce::approximatelyEqual (all[i]->getValue(), s.values[(size_t) i])) all[i]->setValueNotifyingHost (s.values[(size_t) i]);
    patternsFromText (s.cells);
    patternEdited();
}

void SqrtErrorProcessor::rememberForUndo() { undoState = snapshot(); }

void SqrtErrorProcessor::undo()
{
    const auto now = snapshot();
    restore (undoState);
    undoState = now;
}

void SqrtErrorProcessor::clearPattern()
{
    rememberForUndo();
    engine.patterns.clear (shownPattern());
    patternEdited();
}

void SqrtErrorProcessor::copyPattern()
{
    for (int l = 0; l < err::kNumLanes; ++l)
        for (int s = 0; s < err::kMaxSteps; ++s) clipboard[l][s] = engine.patterns.get (shownPattern(), l, s);
}

void SqrtErrorProcessor::pastePattern()
{
    rememberForUndo();
    for (int l = 0; l < err::kNumLanes; ++l)
        for (int s = 0; s < err::kMaxSteps; ++s) engine.patterns.set (shownPattern(), l, s, clipboard[l][s]);
    patternEdited();
}

// A new pattern for the current slot: three to five lanes, errors of 1 to 8 steps, more of them
// towards the end of the pattern.
void SqrtErrorProcessor::randomPattern()
{
    rememberForUndo();
    const int pat = shownPattern(), steps = juce::jmax (1, juce::roundToInt (paramValue ("seq_steps")));
    engine.patterns.clear (pat);
    juce::Array<int> lanes { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
    for (int i = lanes.size(); --i > 0;) lanes.swap (i, random.nextInt (i + 1));
    const int count = 3 + random.nextInt (3);
    for (int k = 0; k < count; ++k)
    {
        const int lane = lanes[k];
        const bool longOnes = lane == err::Scratch || lane == err::Codec || lane == err::Spin;
        for (int s = 0; s < steps;)
        {
            const float late = 0.10f + 0.16f * (float) s / (float) steps;
            if (random.nextFloat() >= late) { ++s; continue; }
            const int len = 1 << random.nextInt (longOnes ? 4 : 3);
            const int level = 45 + random.nextInt (56);
            for (int j = 0; j < len && s < steps; ++j, ++s)
                engine.patterns.set (pat, lane, s, (juce::uint8) (level | (j > 0 ? err::PatternBank::kTie : 0)));
            ++s;
        }
    }
    auto& seed = param ("seed");
    seed.setValueNotifyingHost (random.nextFloat());
    patternEdited();
}

// Small changes to what is there: a few cells and a few knobs of the lanes.
void SqrtErrorProcessor::mutate()
{
    rememberForUndo();
    const int pat = shownPattern(), steps = juce::jmax (1, juce::roundToInt (paramValue ("seq_steps")));
    auto& bank = engine.patterns;
    for (int k = 0; k < 5; ++k)
    {
        const int lane = random.nextInt (err::kNumLanes), s = random.nextInt (steps);
        const auto c = bank.get (pat, lane, s);
        if (err::PatternBank::level (c) == 0) bank.set (pat, lane, s, (juce::uint8) (40 + random.nextInt (61)));
        else if (random.nextInt (3) == 0) bank.set (pat, lane, s, 0);
        else bank.set (pat, lane, s, (juce::uint8) ((20 + random.nextInt (81)) | (random.nextBool() ? err::PatternBank::kTie : 0)));
    }
    juce::Array<juce::RangedAudioParameter*> knobs;
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            for (auto* pre : prefix)
                if (rp->getParameterID().startsWith (juce::String (pre) + "_") && ! rp->getParameterID().endsWith ("_on")
                    && ! rp->getParameterID().endsWith ("_trig") && ! rp->getParameterID().endsWith ("_chance"))
                    knobs.add (rp);
    for (int k = 0; k < 6; ++k)
    {
        auto* p = knobs[random.nextInt (knobs.size())];
        const float v = juce::jlimit (0.0f, 1.0f, p->getValue() + (random.nextFloat() - 0.5f) * 0.5f);
        p->setValueNotifyingHost (p->convertTo0to1 (p->convertFrom0to1 (v)));
    }
    patternEdited();
}

// ---- state --------------------------------------------------------------------------------

juce::String SqrtErrorProcessor::patternsToText() const
{
    juce::MemoryBlock mb;
    for (int p = 0; p < err::kNumPatterns; ++p)
        for (int l = 0; l < err::kNumLanes; ++l)
            for (int s = 0; s < err::kMaxSteps; ++s)
            {
                const juce::uint8 c = engine.patterns.get (p, l, s);
                mb.append (&c, 1);
            }
    return juce::String::toHexString (mb.getData(), (int) mb.getSize(), 0);
}

void SqrtErrorProcessor::patternsFromText (const juce::String& text)
{
    juce::MemoryBlock mb;
    mb.loadFromHexString (text);
    if (mb.getSize() != (size_t) (err::kNumPatterns * err::kNumLanes * err::kMaxSteps)) return;
    size_t i = 0;
    for (int p = 0; p < err::kNumPatterns; ++p)
        for (int l = 0; l < err::kNumLanes; ++l)
            for (int s = 0; s < err::kMaxSteps; ++s)
            {
                const auto c = (juce::uint8) mb[i++];
                engine.patterns.set (p, l, s, err::PatternBank::level (c) > 100 ? 0 : c);
            }
}

void SqrtErrorProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("program", program, nullptr);
    state.setProperty ("cells", patternsToText(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void SqrtErrorProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            program = juce::jlimit (0, getNumPrograms() - 1, (int) tree.getProperty ("program", 0));
            patternsFromText (tree.getProperty ("cells").toString());
            apvts.replaceState (tree);
            midiPattern.store (-1);
            for (auto* pre : prefix) param (juce::String (pre) + "_trig").setValueNotifyingHost (0.0f);   // never reopen with an error held
            undoState = snapshot();
        }
}

juce::AudioProcessorEditor* SqrtErrorProcessor::createEditor() { return new SqrtErrorEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SqrtErrorProcessor(); }
