#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "RetroWidgets.h"

// The pattern: 9 lanes of up to 32 steps, the pads that hold an error by hand, and the output
// waveform drawn under the steps where it was made.
class SequencerView : public juce::Component, public juce::TooltipClient
{
public:
    explicit SequencerView (SqrtErrorProcessor&);
    ~SequencerView() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    void tick();

    static constexpr int headerWidth = 112, rulerHeight = 13, rowHeight = 23, scopeHeight = 48;
    static constexpr int preferredHeight = rulerHeight + err::kNumLanes * rowHeight + 4 + scopeHeight;

private:
    int steps() const { return juce::jlimit (1, err::kMaxSteps, juce::roundToInt (proc.paramValue ("seq_steps"))); }
    int stepX (int step) const { return headerWidth + (getWidth() - headerWidth - 1) * step / steps(); }
    int stepAt (int x) const;
    int rowY (int lane) const { return rulerHeight + lane * rowHeight; }
    juce::Rectangle<int> padArea (int lane) const { return { 1, rowY (lane) + 2, 18, 18 }; }
    juce::Rectangle<int> nameArea (int lane) const { return { 25, rowY (lane) + 2, headerWidth - 32, 18 }; }
    juce::uint8 cell (int lane, int step) const { return proc.engine.patterns.get (proc.shownPattern(), lane, step); }
    void setCell (int lane, int step, int level, bool tie);
    void press (int lane, bool down);

    SqrtErrorProcessor& proc;
    enum class Drag { None, Undecided, Level, Length } drag = Drag::None;
    int dragLane = 0, dragStep = 0, dragEnd = 0, dragLevel = 100, pressed = -1;
    bool existed = false;
    juce::uint8 before[err::kMaxSteps] {};
    juce::Point<int> hover { -1, -1 };
    int shownStep = -1, shownPattern = -1, shownSteps = 0;
    float levels[err::kNumLanes] {};
    bool ons[err::kNumLanes] {};
    juce::uint32 cellsHash = 0;
};

// The disc as a desktop icon of the old Mac, its name selected while an error runs.
class DiscView : public juce::Component
{
public:
    explicit DiscView (SqrtErrorProcessor& p) : proc (p) { setOpaque (true); setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
    void tick();

private:
    SqrtErrorProcessor& proc;
    juce::Image image;
    float angle = 0.6f;
    bool shake = false, busy = false;
};

// What went wrong, line by line.
class ErrorLog : public juce::Component
{
public:
    explicit ErrorLog (SqrtErrorProcessor&);
    void paint (juce::Graphics&) override;
    void tick();

private:
    juce::String describe (int lane) const;
    SqrtErrorProcessor& proc;
    juce::StringArray lines;
    juce::uint32 seen[err::kNumLanes] {}, total = 0, lostSamples = 0, lostFrames = 0;
};
