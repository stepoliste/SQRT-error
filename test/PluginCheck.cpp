// Headless check of the SQRT error plugin: programs, MIDI, patterns, state, bypass, editor PNG.
#include "../plugin/PluginProcessor.h"
#include "../plugin/PluginEditor.h"
#include "wav_io.h"
#include <cmath>
#include <cstdio>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

struct Song : public juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm);
        i.setPpqPosition (ppq);
        i.setIsPlaying (playing);
        return i;
    }
};

static std::vector<float> chord (double sr, double seconds)
{
    std::vector<float> out ((size_t) (sr * seconds));
    const double f[] { 110, 164.81, 220, 261.63, 329.63 };
    for (size_t i = 0; i < out.size(); ++i)
    {
        double v = 0;
        for (double hz : f)
            for (int h = 1; h < 6; ++h) v += std::sin (2 * M_PI * hz * h * (double) i / sr) / (h * h);
        out[i] = (float) (0.09 * v * (0.7 + 0.3 * std::sin (2 * M_PI * 2.0 * (double) i / sr)));
    }
    return out;
}

static std::vector<float> render (juce::AudioProcessor& p, Song& song, const std::vector<float>& in, double sr, const juce::MidiMessage* first = nullptr, bool bypass = false)
{
    const int block = 512;
    juce::AudioBuffer<float> buf (2, block);
    std::vector<float> out;
    for (size_t pos = 0; pos + block <= in.size(); pos += block)
    {
        for (int ch = 0; ch < 2; ++ch) buf.copyFrom (ch, 0, &in[pos], block);
        juce::MidiBuffer m;
        if (first != nullptr && pos == 0) m.addEvent (*first, 100);
        if (bypass) p.processBlockBypassed (buf, m); else p.processBlock (buf, m);
        for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
        song.ppq += block / sr * song.bpm / 60.0;
    }
    return out;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> proc (createPluginFilter());
    auto* sp = dynamic_cast<SqrtErrorProcessor*> (proc.get());
    const double sr = 48000.0;
    Song song;
    proc->setPlayHead (&song);
    proc->setPlayConfigDetails (2, 2, sr, 512);
    proc->prepareToPlay (sr, 512);
    const int lat = proc->getLatencySamples();
    std::printf ("latency %d samples, %d parameters, %d programs\n", lat, (int) proc->getParameters().size(), proc->getNumPrograms());
    const auto in = chord (sr, 8.0);

    for (int i = 0; i < proc->getNumPrograms(); ++i)
    {
        proc->setCurrentProgram (i);
        proc->prepareToPlay (sr, 512);
        song.ppq = 0;
        const auto out = render (*proc, song, in, sr);
        double sum = 0, diff = 0;
        float peak = 0;
        bool finite = true;
        for (size_t k = (size_t) lat; k < out.size(); ++k)
        {
            finite = finite && std::isfinite (out[k]);
            sum += (double) out[k] * out[k];
            peak = std::max (peak, std::abs (out[k]));
            diff += std::abs (out[k] - in[k - (size_t) lat]) > 1e-3f ? 1 : 0;
        }
        const double db = juce::Decibels::gainToDecibels (std::sqrt (sum / (double) out.size()));
        const double changed = 100.0 * diff / (double) out.size();
        const bool empty = i == proc->getNumPrograms() - 1;
        check (finite && db > -40 && db < -6 && peak < 1.3f && (empty ? changed == 0 : changed > 10),
               "program " + proc->getProgramName (i).paddedRight (' ', 24) + juce::String (db, 1) + " dB, peak " + juce::String (peak, 2) + ", " + juce::String (changed, 0) + "% changed");
    }

    // MIDI: one note = one error, another = a pattern
    {
        proc->setCurrentProgram (proc->getNumPrograms() - 1);
        proc->prepareToPlay (sr, 512);
        const auto on = juce::MidiMessage::noteOn (10, 36 + err::Hang, (juce::uint8) 127), off = juce::MidiMessage::noteOff (10, 36 + err::Hang);
        const auto a = render (*proc, song, in, sr, &on), b = render (*proc, song, in, sr, &off);
        int same = 0, clean = 0;
        for (size_t k = 100000; k < 200000; ++k) { same += std::abs (a[k] - a[k + 512]) < 1e-6f; clean += b[k] == in[k - (size_t) lat]; }
        check (same == 100000 && clean == 100000, "MIDI note 41 holds the driver (" + juce::String (same) + "), note off lets go (" + juce::String (clean) + ")");
        const auto pat = juce::MidiMessage::noteOn (10, 50, (juce::uint8) 100);
        render (*proc, song, std::vector<float> (2048), sr, &pat);
        check (sp->shownPattern() == 2, "MIDI note 50 selects pattern C");
        sp->selectPattern (0);
    }

    // bypass keeps the latency
    {
        proc->setCurrentProgram (3);
        const auto out = render (*proc, song, in, sr, nullptr, true);
        int same = 0;
        for (size_t k = 10000; k < 200000; ++k) same += out[k] == in[k - (size_t) lat];
        check (same == 190000, "bypass = the input, delayed by the latency");
    }

    // random, mutate, undo, state
    {
        proc->setCurrentProgram (1);
        auto cells = [] (SqrtErrorProcessor& p) { juce::String s; for (int pt = 0; pt < 8; ++pt) for (int l = 0; l < err::kNumLanes; ++l) for (int k = 0; k < 32; ++k) s << (int) p.engine.patterns.get (pt, l, k) << " "; return s; };
        const auto before = cells (*sp);
        sp->randomPattern();
        const auto after = cells (*sp);
        sp->undo();
        check (before != after && cells (*sp) == before, "RANDOM writes a pattern, UNDO takes it back");
        const float radius = sp->paramValue ("radius");
        sp->mutate();
        sp->param ("skip_seek").setValueNotifyingHost (sp->param ("skip_seek").convertTo0to1 (33.0f));
        juce::MemoryBlock mb;
        proc->getStateInformation (mb);
        std::unique_ptr<juce::AudioProcessor> other (createPluginFilter());
        other->setStateInformation (mb.getData(), (int) mb.getSize());
        auto* o = dynamic_cast<SqrtErrorProcessor*> (other.get());
        check (cells (*o) == cells (*sp) && std::abs (o->paramValue ("skip_seek") - 33.0f) < 0.1f && std::abs (o->paramValue ("radius") - radius) < 0.1f && o->getCurrentProgram() == 1,
               "state round trip with patterns (" + juce::String ((int) mb.getSize()) + " bytes)");
    }

    // editor with live audio, then PNGs: plugin_check [program ...]
    std::vector<int> shots;
    for (int i = 1; i < argc; ++i) shots.push_back (juce::String (argv[i]).getIntValue());
    if (shots.empty()) shots.push_back (0);
    for (int prog : shots)
    {
        proc->setCurrentProgram (prog);
        proc->prepareToPlay (sr, 512);
        song.ppq = 0;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setVisible (true);
        const int block = 512, blocks = (int) (sr * 3.4) / block;
        juce::AudioBuffer<float> buf (2, block);
        double paintMs = 0;
        for (int k = 0; k < blocks; ++k)
        {
            for (int ch = 0; ch < 2; ++ch) buf.copyFrom (ch, 0, &in[(size_t) (k * block)], block);
            juce::MidiBuffer m;
            proc->processBlock (buf, m);
            song.ppq += block / sr * 2.0;
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        }
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        paintMs = juce::Time::getMillisecondCounterHiRes() - t0;
        juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile ("editor_" + juce::String (prog) + ".png");
        out.deleteFile();
        juce::FileOutputStream os (out);
        juce::PNGImageFormat().writeImageToStream (img, os);
        std::printf ("editor %dx%d, full paint at 2x %.1f ms -> %s\n", ed->getWidth(), ed->getHeight(), paintMs, out.getFileName().toRawUTF8());
    }

    std::printf ("\n%d failure(s)\n", failures);
    return failures;
}
