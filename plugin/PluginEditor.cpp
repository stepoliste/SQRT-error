#include "PluginEditor.h"
#include <cmath>

namespace
{
constexpr int titleBarHeight = 20;
constexpr int topBarBottom = 62;
constexpr int margin = 10;
constexpr int gap = 8;
constexpr int rowHeight = 92;
const char* const productTitle = "SQRT ERROR";
} // namespace

template <typename T, typename... Args>
T& SqrtErrorEditor::make (Args&&... args)
{
    auto c = std::make_unique<T> (std::forward<Args> (args)...);
    auto& ref = *c;
    content.addAndMakeVisible (ref);
    owned.push_back (std::move (c));
    return ref;
}

SqrtErrorEditor::Item SqrtErrorEditor::knob (const char* id, const char* label, const char* tip)
{
    auto& v = make<ValueBox> (proc.param (id), label);
    v.setTooltip (tip);
    return { &v, 1.0f, false };
}

SqrtErrorEditor::Item SqrtErrorEditor::choice (const char* id, const char* label, const char* tip, float units)
{
    auto& c = make<ChoiceBox> (proc.param (id), label);
    c.setTooltip (tip);
    return { &c, units, true };
}

RetroButton& SqrtErrorEditor::action (const char* text, const char* tip, std::function<void()> fn)
{
    auto& b = make<RetroButton> (text);
    b.setTooltip (tip);
    b.onClick = std::move (fn);
    return b;
}

SqrtErrorEditor::SqrtErrorEditor (SqrtErrorProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (content);
    content.setBounds (0, 0, designWidth, designHeight);

    auto& seqPanel = make<Panel> ("Pattern");
    auto& discPanel = make<Panel> ("Disc and errors");
    for (int l = 0; l < err::kNumLanes; ++l) lanePanels[l] = &make<Panel> (err::laneName (l));
    auto& sequencePanel = make<Panel> ("Sequence");
    auto& playerPanel = make<Panel> ("Player");
    auto& genPanel = make<Panel> ("Generations");
    auto& outPanel = make<Panel> ("Output");

    // ---- top bar ----
    programBox = &make<ChoiceBox> ("PROGRAM", proc.getProgramName (proc.getCurrentProgram()), SqrtErrorProcessor::programNames(),
                                   [this] (int i) { proc.rememberForUndo(); proc.setCurrentProgram (i); });
    programBox->setBounds (margin, titleBarHeight + 5, 236, ChoiceBox::preferredHeight);
    int x = 274;
    const int by = titleBarHeight + 10, bh = 23;
    for (int i = 0; i < err::kNumPatterns; ++i)
    {
        patternButtons[i] = &action (juce::String::charToString ((juce::juce_wchar) ('A' + i)).toRawUTF8(), "Pattern (MIDI notes 48 to 55). A dot marks the one that plays when CHAIN is on.",
                                     [this, i] { proc.selectPattern (i); });
        patternButtons[i]->setBounds (x, by, 27, bh);
        x += 30;
    }
    x += 16;
    struct { const char* name; const char* tip; std::function<void()> fn; } buttons[] = {
        { "MUTATE", "Changes a few cells and a few knobs of the errors", [this] { proc.mutate(); } },
        { "RANDOM", "Writes a new pattern here, with a new seed", [this] { proc.randomPattern(); } },
        { "CLEAR", "Empties this pattern", [this] { proc.clearPattern(); } },
        { "COPY", "Copies this pattern", [this] { proc.copyPattern(); } },
        { "PASTE", "Pastes the copied pattern here", [this] { proc.pastePattern(); } },
        { "UNDO", "Takes back the last change to the pattern or program. Again = redo", [this] { proc.undo(); } },
    };
    for (auto& b : buttons)
    {
        action (b.name, b.tip, b.fn).setBounds (x, by, 82, bh);
        x += 88;
    }

    // ---- pattern and disc ----
    const int top = topBarBottom + 6, seqWidth = 866;
    seqPanel.setBounds (margin, top, seqWidth, Panel::headerHeight + 10 + SequencerView::preferredHeight);
    sequencer = &make<SequencerView> (proc);
    sequencer->setBounds (margin + 8, top + Panel::headerHeight + 5, seqWidth - 16, SequencerView::preferredHeight);
    discPanel.setBounds (margin + seqWidth + gap, top, designWidth - 2 * margin - seqWidth - gap, seqPanel.getHeight());
    auto inside = discPanel.getBounds().withTrimmedTop (Panel::headerHeight + 6).reduced (8, 4);
    disc = &make<DiscView> (proc);
    disc->setBounds (inside.removeFromLeft (206));
    inside.removeFromLeft (8);
    log = &make<ErrorLog> (proc);
    log->setBounds (inside);

    // ---- errors ----
    using namespace err;
    const char* chanceTip = "How often the steps of the pattern (and the random errors) really happen";
    rows[0] = {
        { lanePanels[Signal], { choice ("sig_mode", "MODE", "Click: one sample. Sine: a pure tone. Pulse: a train of clicks. Stream: the bits of the input read as audio. Mixed: a different one each time"),
                                choice ("sig_rate", "RATE", "Repeats inside a long cell, jumping between left and right", 1.2f),
                                knob ("sig_pitch", "PITCH", "Pitch of the tone, speed of noise and data. Lower cells go down, four octaves"),
                                knob ("sig_length", "LENGTH", "Length of each sound. Hold = until the cell ends"),
                                knob ("sig_level", "LEVEL", "Level of the signal"),
                                knob ("sig_chance", "CHANCE", chanceTip) } },
        { lanePanels[Shuffle], { choice ("shuf_slice", "SLICE", "Length of the slices, on the grid"),
                                 choice ("shuf_range", "RANGE", "How far back the slices are taken from"),
                                 knob ("shuf_reverse", "REVERSE", "Chance that a slice plays backwards"),
                                 knob ("shuf_octave", "OCTAVE", "Chance that a slice plays at half or double speed"),
                                 knob ("shuf_chance", "CHANCE", chanceTip) } },
        { lanePanels[Repeat], { choice ("rep_size", "SIZE", "Length of the repeated buffer. Lower cells halve it"),
                                knob ("rep_accel", "ACCEL", "Every repeat gets shorter (up) or longer (down)"),
                                knob ("rep_pitch", "PITCH", "Semitones added at every repeat"),
                                knob ("rep_decay", "DECAY", "Every repeat gets quieter"),
                                knob ("rep_chance", "CHANCE", chanceTip) } },
        { lanePanels[Spin], { choice ("spin_mode", "MODE", "Stop, Start: the motor brakes or takes off. Back: rewinds. Half: an octave down. Wobble: the hole is off centre"),
                              choice ("spin_time", "TIME", "How long the motor takes"),
                              knob ("spin_wobble", "WOBBLE", "Off-centre disc: pitch waves, one per turn"),
                              knob ("spin_chance", "CHANCE", chanceTip) } },
    };
    rows[1] = {
        { lanePanels[Skip], { knob ("skip_tracks", "TRACKS", "How many turns the laser falls back"),
                              knob ("skip_drift", "DRIFT", "Chance of landing one or two turns away from there"),
                              knob ("skip_seek", "SEEK", "Silence while the laser looks for the track"),
                              knob ("skip_chance", "CHANCE", chanceTip) } },
        { lanePanels[Hang], { choice ("hang_buffer", "BUFFER", "Samples in the stuck buffer: small ones buzz, large ones stutter"),
                              knob ("hang_scan", "SCAN", "How fast the stuck buffer moves on: 0 = frozen, low values stretch time"),
                              knob ("hang_crackle", "CRACKLE", "Missing and old buffers"),
                              knob ("hang_spread", "SPREAD", "Left and right loops of different length: slow beats"),
                              knob ("hang_chance", "CHANCE", chanceTip) } },
        { lanePanels[Scratch], { choice ("scr_conceal", "CONCEAL", "What the player does with lost samples. None = the garbage goes to the DAC"),
                                 knob ("scr_damage", "DAMAGE", "Length of a scratch along the track. Under 2.5 mm the CD repairs it, up to 8 mm it hides it, then it drops out"),
                                 knob ("scr_hits", "HITS", "Scratches per turn"),
                                 knob ("scr_dirt", "DIRT", "Random spots"),
                                 knob ("scr_chance", "CHANCE", chanceTip) } },
        { lanePanels[Codec], { knob ("cod_kbps", "BITRATE", "Bits per second of the MDCT codec, for both channels"),
                               choice ("cod_frame", "FRAME", "Samples per frame: large = watery, small = grainy", 1.1f),
                               knob ("cod_loss", "LOSS", "Lost frames, hidden by repeating the last good one"),
                               knob ("cod_garble", "GARBLE", "Corrupt frames decoded anyway: swapped bands, wrong offsets"),
                               knob ("cod_chance", "CHANCE", chanceTip) } },
        { &genPanel, { knob ("gen_amount", "AMOUNT", "The output is burned again on the next disc, with its errors: high = a drone that rots"),
                       choice ("gen_len", "LENGTH", "Time between one generation and the next") } },
    };
    rows[2] = {
        { lanePanels[Data], { choice ("data_mode", "MODE", "What is wrong with the format", 1.45f),
                              knob ("data_bits", "BITS", "Bits per sample"),
                              knob ("data_rate", "RATE", "Sample rate, without filters"),
                              knob ("data_errors", "ERRORS", "How much of the chosen mode"),
                              knob ("data_chance", "CHANCE", chanceTip) } },
        { &sequencePanel, { knob ("errors", "ERRORS", "Random errors everywhere the pattern is empty: works with no pattern at all"),
                            choice ("lock", "LOCK", "Repeats the same random choices every 1 to 8 patterns", 1.1f),
                            knob ("seed", "SEED", "Another number, other random choices"),
                            choice ("seq_rate", "STEP", "Length of one step"),
                            knob ("seq_steps", "STEPS", "Steps in the pattern"),
                            knob ("swing", "SWING", "Delays the even steps"),
                            choice ("chain", "CHAIN", "Plays 2, 4 or 8 patterns in a row, from the selected one", 1.1f) } },
        { &playerPanel, { knob ("radius", "RADIUS", "Where the laser reads: one turn lasts 126 ms at the centre, 291 ms at the edge"),
                          choice ("rev_sync", "TURN", "Locks one turn of the disc to the song"),
                          knob ("click", "CLICK", "Crossfade on every jump: 0 = hard clicks, high = soft") } },
        { &outPanel, { choice ("listen", "LISTEN", "Errors = silence when nothing goes wrong"),
                       knob ("lowcut", "LOW CUT", "Highpass on the effect"),
                       knob ("highcut", "HIGH CUT", "Lowpass on the effect"),
                       knob ("width", "WIDTH", "Stereo width of the effect"),
                       knob ("mix", "MIX", "Dry / wet"),
                       knob ("out", "OUTPUT", "Output level") } },
    };
    radiusBox = rows[2][2].items[0].comp;
    spinTimeBox = rows[0][3].items[1].comp;

    int y = seqPanel.getBottom() + gap;
    for (auto& r : rows) { layoutRow (r, y, rowHeight); y += rowHeight + gap; }

    for (auto& c : owned)
        if (dynamic_cast<Panel*> (c.get()) != nullptr) c->toBack();

    tooltips = std::make_unique<juce::TooltipWindow> (&content, 700);

    setResizable (true, true);
    setResizeLimits (designWidth * 6 / 10, designHeight * 6 / 10, designWidth * 2, designHeight * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) designWidth / (double) designHeight);
    setSize (designWidth, designHeight);

    timerCallback();
    startTimerHz (30);
}

SqrtErrorEditor::~SqrtErrorEditor()
{
    stopTimer();
    tooltips.reset();
    setLookAndFeel (nullptr);
}

void SqrtErrorEditor::paint (juce::Graphics& g) { g.fillAll (retro::paper); }

void SqrtErrorEditor::resized()
{
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) designWidth));
}

void SqrtErrorEditor::layoutRow (std::vector<PanelRow>& row, int y, int height)
{
    constexpr int pad = 4;
    float totalUnits = 0.0f;
    for (auto& pr : row)
        for (auto& item : pr.items) totalUnits += item.units;

    const int panels = (int) row.size();
    const float unit = (float) (designWidth - 2 * margin - gap * (panels - 1) - 2 * pad * panels) / totalUnits;

    float x = (float) margin;
    for (int i = 0; i < panels; ++i)
    {
        auto& pr = row[(size_t) i];
        float units = 0.0f;
        for (auto& item : pr.items) units += item.units;
        int w = juce::roundToInt (units * unit) + 2 * pad;
        if (i == panels - 1) w = designWidth - margin - juce::roundToInt (x);
        pr.panel->setBounds (juce::roundToInt (x), y, w, height);

        const int top = y + Panel::headerHeight + 2;
        const int inner = height - Panel::headerHeight - 2 - 4;
        float cx = x + (float) pad;
        for (auto& item : pr.items)
        {
            const int iw = juce::roundToInt (item.units * unit);
            const int ix = juce::roundToInt (cx);
            if (item.choice) item.comp->setBounds (ix + 3, top + (inner - ChoiceBox::preferredHeight) / 2, iw - 5, ChoiceBox::preferredHeight);
            else item.comp->setBounds (ix, top + (inner - ValueBox::preferredHeight) / 2, iw, ValueBox::preferredHeight);
            cx += (float) iw;
        }
        x += (float) w + (float) gap;
    }
}

void SqrtErrorEditor::timerCallback()
{
    sequencer->tick();
    disc->tick();
    log->tick();

    auto& d = proc.engine.display;
    for (int l = 0; l < err::kNumLanes; ++l) lanePanels[l]->setInverted (d.level[l].load() > 0.0f);
    const int shown = proc.shownPattern(), playing = d.pattern.load();
    for (int i = 0; i < err::kNumPatterns; ++i)
    {
        auto& b = *patternButtons[i];
        b.setToggleState (i == shown, juce::dontSendNotification);
        const juce::String text = juce::String::charToString ((juce::juce_wchar) ('A' + i)) + (i == playing && i != shown ? "." : "");
        if (b.getButtonText() != text) b.setButtonText (text);
    }
    radiusBox->setAlpha (proc.paramValue ("rev_sync") > 0.5f ? 0.4f : 1.0f);
    spinTimeBox->setAlpha (proc.paramValue ("spin_mode") > 3.5f ? 0.4f : 1.0f);

    if (proc.getCurrentProgram() != shownProgram)
    {
        shownProgram = proc.getCurrentProgram();
        programBox->setPlaceholder (proc.getProgramName (shownProgram));
    }
}

void SqrtErrorEditor::Content::paint (juce::Graphics& g)
{
    using namespace retro;
    const auto all = getLocalBounds();
    g.fillAll (paper);
    g.setColour (ink);
    g.drawRect (all, 1);

    auto title = all.withHeight (titleBarHeight);
    stripes (g, title.reduced (3, 4).withTrimmedTop (1));
    g.fillRect (0, titleBarHeight, all.getWidth(), 1);
    g.setFont (font (12.0f));
    const int tw = juce::GlyphArrangement::getStringWidthInt (font (12.0f), productTitle) + 20;
    auto titleBox = juce::Rectangle<int> (tw, titleBarHeight - 2).withCentre ({ all.getCentreX(), titleBarHeight / 2 });
    g.setColour (paper);
    g.fillRect (titleBox);
    g.setColour (ink);
    g.drawText (productTitle, titleBox, juce::Justification::centred, false);

    g.fillRect (0, topBarBottom, all.getWidth(), 1);
    g.drawText ("@square_____root", all.getWidth() - margin - 160, titleBarHeight + 12, 160, 18, juce::Justification::centredRight, false);
}
