#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "engine.h"
#include <vector>

// SQRT error: audio effect with MIDI input. Notes 36-44 (C1-G#1 in Live) hold one error each, notes
// 48-55 (C2-G2) choose the pattern.
class SqrtErrorProcessor : public juce::AudioProcessor
{
public:
    SqrtErrorProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SQRT error"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return program; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int size) override;

    static juce::StringArray programNames();
    float paramValue (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    juce::RangedAudioParameter& param (const juce::String& id) { return *apvts.getParameter (id); }

    // ---- patterns, message thread ----
    err::Engine engine;
    int shownPattern() const;                 // the one being edited: PATTERN, or the last MIDI choice
    void selectPattern (int index);
    void patternEdited();                     // tells the host that the project changed
    void rememberForUndo();
    void undo();                              // swaps with the remembered state, so twice = redo
    void mutate();
    void randomPattern();
    void clearPattern();
    void copyPattern();
    void pastePattern();

    static const char* const prefix[err::kNumLanes];   // parameter id prefixes, by lane
    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    err::Params readParams() const;
    void run (juce::AudioBuffer<float>&, juce::MidiBuffer&, bool bypassed);
    juce::String patternsToText() const;
    void patternsFromText (const juce::String&);

    struct Snapshot { std::vector<float> values; juce::String cells; };
    Snapshot snapshot() const;
    void restore (const Snapshot&);

    int program = 0;
    std::atomic<int> midiPattern { -1 };
    int lastPatternParam = 0;
    Snapshot undoState;
    juce::uint8 clipboard[err::kNumLanes][err::kMaxSteps] {};
    std::vector<float> scratchBuffer;
    juce::Random random;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SqrtErrorProcessor)
};
