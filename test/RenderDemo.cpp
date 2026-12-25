// Runs a WAV file through a factory program: render_demo in.wav out.wav program bpm [seconds]
#include <juce_audio_formats/juce_audio_formats.h>
#include "../plugin/PluginProcessor.h"
#include "wav_io.h"

struct Song : public juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (true);
        return i;
    }
};

int main (int argc, char** argv)
{
    if (argc < 5) return 1;
    juce::ScopedJuceInitialiser_GUI gui;
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (new juce::FileInputStream (juce::File (argv[1])), true));
    if (reader == nullptr) return 1;
    const double sr = reader->sampleRate;
    const int length = argc > 5 ? (int) (juce::String (argv[5]).getDoubleValue() * sr) : (int) reader->lengthInSamples;
    juce::AudioBuffer<float> in (2, (int) reader->lengthInSamples);
    reader->read (&in, 0, in.getNumSamples(), 0, true, true);

    SqrtErrorProcessor p;
    Song song;
    song.bpm = juce::String (argv[4]).getDoubleValue();
    p.setPlayHead (&song);
    p.setPlayConfigDetails (2, 2, sr, 512);
    p.setCurrentProgram (juce::String (argv[3]).getIntValue());
    p.prepareToPlay (sr, 512);
    std::vector<float> out;
    juce::AudioBuffer<float> b (2, 512);
    const int lat = p.getLatencySamples();
    for (int pos = 0; pos < length + lat; pos += 512)
    {
        b.clear();
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i) if (pos + i < in.getNumSamples()) b.setSample (ch, i, in.getSample (ch, pos + i));
        juce::MidiBuffer m;
        p.processBlock (b, m);
        song.ppq += 512 / sr * song.bpm / 60.0;
        for (int i = 0; i < 512; ++i) if (pos + i >= lat) { out.push_back (b.getSample (0, i)); out.push_back (b.getSample (1, i)); }
    }
    return wav::write (argv[2], out, 2, sr) ? 0 : 1;
}
