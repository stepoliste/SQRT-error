#pragma once
#include "Displays.h"
#include <memory>
#include <vector>

class SqrtErrorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SqrtErrorEditor (SqrtErrorProcessor&);
    ~SqrtErrorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int designWidth = 1280;
    static constexpr int designHeight = 688;

private:
    struct Content : public juce::Component
    {
        void paint (juce::Graphics&) override;
    };
    struct Item
    {
        juce::Component* comp = nullptr;
        float units = 1.0f;
        bool choice = false;
    };
    struct PanelRow
    {
        Panel* panel;
        std::vector<Item> items;
    };

    void timerCallback() override;
    void layoutRow (std::vector<PanelRow>& row, int y, int height);

    template <typename T, typename... Args>
    T& make (Args&&... args);
    Item knob (const char* id, const char* label, const char* tip);
    Item choice (const char* id, const char* label, const char* tip, float units = 1.3f);
    RetroButton& action (const char* text, const char* tip, std::function<void()> fn);

    SqrtErrorProcessor& proc;
    retro::LookAndFeel lookAndFeel;
    Content content;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::unique_ptr<juce::TooltipWindow> tooltips;

    SequencerView* sequencer = nullptr;
    DiscView* disc = nullptr;
    ErrorLog* log = nullptr;
    ChoiceBox* programBox = nullptr;
    RetroButton* patternButtons[err::kNumPatterns] {};
    Panel* lanePanels[err::kNumLanes] {};
    juce::Component* radiusBox = nullptr;
    juce::Component* spinTimeBox = nullptr;
    std::vector<PanelRow> rows[3];
    int shownProgram = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SqrtErrorEditor)
};
