#include "Displays.h"
#include <cmath>

using namespace retro;

// ---- SequencerView -----------------------------------------------------------------------

SequencerView::SequencerView (SqrtErrorProcessor& p) : proc (p) { setOpaque (true); }
SequencerView::~SequencerView() { if (pressed >= 0) press (pressed, false); }

int SequencerView::stepAt (int x) const
{
    const int n = steps();
    for (int s = 0; s < n; ++s) if (x < stepX (s + 1)) return s;
    return n - 1;
}

void SequencerView::setCell (int lane, int step, int level, bool tie)
{
    proc.engine.patterns.set (proc.shownPattern(), lane, step,
                              (juce::uint8) (juce::jlimit (0, 100, level) | (tie && level > 0 ? err::PatternBank::kTie : 0)));
}

void SequencerView::press (int lane, bool down)
{
    auto& p = proc.param (juce::String (SqrtErrorProcessor::prefix[lane]) + "_trig");
    if (down) p.beginChangeGesture();
    p.setValueNotifyingHost (down ? 1.0f : 0.0f);
    if (! down) p.endChangeGesture();
    pressed = down ? lane : -1;
    repaint (0, rowY (lane), headerWidth, rowHeight);
}

void SequencerView::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::None;
    const int lane = (e.y - rulerHeight) / rowHeight;
    if (e.y < rulerHeight || lane >= err::kNumLanes) return;
    if (padArea (lane).expanded (2).contains (e.getPosition())) { press (lane, true); return; }
    if (e.x < headerWidth)
    {
        if (nameArea (lane).contains (e.getPosition()))
        {
            auto& p = proc.param (juce::String (SqrtErrorProcessor::prefix[lane]) + "_on");
            p.beginChangeGesture();
            p.setValueNotifyingHost (p.getValue() > 0.5f ? 0.0f : 1.0f);
            p.endChangeGesture();
        }
        return;
    }
    proc.rememberForUndo();
    dragLane = lane;
    dragStep = dragEnd = stepAt (e.x);
    for (int s = 0; s < err::kMaxSteps; ++s) before[s] = cell (lane, s);
    const auto c = before[dragStep];
    existed = err::PatternBank::level (c) > 0;
    if (e.mods.isPopupMenu() || e.mods.isAltDown())
    {
        // right click: join to the previous step, or split
        if (existed && dragStep > 0 && err::PatternBank::level (before[dragStep - 1]) > 0)
            setCell (lane, dragStep, err::PatternBank::level (c), ! err::PatternBank::tied (c));
        proc.patternEdited();
        repaint();
        return;
    }
    dragLevel = existed ? err::PatternBank::level (c) : 100;
    if (! existed) setCell (lane, dragStep, 100, false);
    drag = Drag::Undecided;
    repaint();
}

void SequencerView::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::None) return;
    if (drag == Drag::Undecided)
    {
        if (stepAt (e.x) != dragStep && std::abs (e.getDistanceFromDragStartX()) > std::abs (e.getDistanceFromDragStartY())) drag = Drag::Length;
        else if (std::abs (e.getDistanceFromDragStartY()) > 4) drag = Drag::Level;
        else return;
    }
    if (drag == Drag::Level)
    {
        const int level = juce::jlimit (5, 100, dragLevel - e.getDistanceFromDragStartY() * (e.mods.isShiftDown() ? 1 : 2));
        setCell (dragLane, dragStep, level, err::PatternBank::tied (before[dragStep]));
    }
    else
    {
        // to the right: one long error; back over it: shorter again
        const int end = juce::jmax (dragStep, stepAt (juce::jlimit (headerWidth, getWidth() - 1, e.x)));
        for (int s = dragStep + 1; s < steps(); ++s)
        {
            if (s <= end) setCell (dragLane, s, dragLevel, true);
            else
            {
                const bool orphan = err::PatternBank::tied (before[s]);   // the tail of the error being shortened
                proc.engine.patterns.set (proc.shownPattern(), dragLane, s, orphan ? (juce::uint8) 0 : before[s]);
                if (! orphan) for (int k = s; k < steps(); ++k) proc.engine.patterns.set (proc.shownPattern(), dragLane, k, before[k]);
                if (! orphan) break;
            }
        }
        dragEnd = end;
    }
    repaint();
}

void SequencerView::mouseUp (const juce::MouseEvent&)
{
    if (pressed >= 0) { press (pressed, false); return; }
    if (drag == Drag::None) return;
    if (drag == Drag::Undecided && existed)
    {
        // a click on a cell removes it; a following tied cell becomes the start of its own error
        setCell (dragLane, dragStep, 0, false);
        if (dragStep + 1 < err::kMaxSteps)
        {
            const auto next = cell (dragLane, dragStep + 1);
            if (err::PatternBank::tied (next)) setCell (dragLane, dragStep + 1, err::PatternBank::level (next), false);
        }
    }
    drag = Drag::None;
    proc.patternEdited();
    repaint();
}

void SequencerView::mouseMove (const juce::MouseEvent& e)
{
    const int lane = (e.y - rulerHeight) / rowHeight;
    const juce::Point<int> h = e.x >= headerWidth && e.y >= rulerHeight && lane < err::kNumLanes ? juce::Point<int> (stepAt (e.x), lane) : juce::Point<int> (-1, -1);
    if (h != hover) { hover = h; repaint(); }
}

void SequencerView::mouseExit (const juce::MouseEvent&) { hover = { -1, -1 }; repaint(); }

juce::String SequencerView::getTooltip()
{
    const auto m = getMouseXYRelative();
    const int lane = (m.y - rulerHeight) / rowHeight;
    if (m.y < rulerHeight || lane >= err::kNumLanes) return {};
    static const char* const what[] = {
        "clicks, pure tones, noise and raw data in place of the input. Height = pitch, four octaves (clicks: level)",
        "slices of the last beats in the wrong order. Height = how many slices are replaced",
        "the buffer starts again. Height = size: full, 1/2, 1/4, 1/8",
        "the motor stops, starts, goes back or slows down. Height = how far",
        "the laser falls back one or more turns. Height = how stuck it is",
        "the driver repeats one small buffer. Height = pitch, two octaves",
        "scratches and dirt, with the real error correction of a CD. Height = damage",
        "a starved codec, lost and corrupt frames. Height = damage",
        "right samples, wrong format. Height = wet level" };
    if (padArea (lane).contains (m)) return juce::String (err::laneName (lane)) + ": hold to play it (MIDI note " + juce::String (36 + lane) + ")";
    if (nameArea (lane).contains (m)) return juce::String (err::laneName (lane)) + ": " + what[lane] + ". Click = on/off";
    if (m.x >= headerWidth && drag == Drag::None) return "Click = add / remove. Drag up or down = height, right = longer. Right click = join / split";
    return {};
}

void SequencerView::tick()
{
    auto& d = proc.engine.display;
    const int step = d.step.load(), pat = proc.shownPattern(), n = steps();
    juce::uint32 h = 0;
    for (int l = 0; l < err::kNumLanes; ++l)
        for (int s = 0; s < n; ++s) h = h * 16777619u ^ cell (l, s);
    bool changed = step != shownStep || pat != shownPattern || n != shownSteps || h != cellsHash;
    for (int l = 0; l < err::kNumLanes; ++l)
    {
        const float v = d.level[l].load();
        const bool on = proc.paramValue (juce::String (SqrtErrorProcessor::prefix[l]) + "_on") > 0.5f;
        changed = changed || ! juce::approximatelyEqual (v, levels[l]) || on != ons[l];
        levels[l] = v;
        ons[l] = on;
    }
    shownStep = step;
    shownPattern = pat;
    shownSteps = n;
    cellsHash = h;
    if (changed) repaint();
    else repaint (headerWidth, rowY (err::kNumLanes), getWidth() - headerWidth, scopeHeight + 4);
}

void SequencerView::paint (juce::Graphics& g)
{
    const int n = steps(), pat = proc.shownPattern(), bottom = rowY (err::kNumLanes);
    auto& d = proc.engine.display;
    const bool here = d.pattern.load() == pat;
    const int play = here ? shownStep : -1;
    const auto clip = g.getClipBounds();
    g.fillAll (paper);
    g.setColour (ink);

    if (clip.getY() < bottom)
    {
        // ruler
        g.setFont (font (9.0f));
        for (int s = 0; s < n; ++s)
        {
            const auto r = juce::Rectangle<int> (stepX (s), 0, stepX (s + 1) - stepX (s), rulerHeight - 1);
            if (s == play) { g.fillRect (r.reduced (1, 0)); g.setColour (paper); }
            if (n <= 16 || s % 4 == 0 || s == play) g.drawText (juce::String (s + 1), r, juce::Justification::centred, false);
            g.setColour (ink);
        }

        for (int l = 0; l < err::kNumLanes; ++l)
        {
            const int y = rowY (l);
            // pad: fills while the error runs
            const auto pad = padArea (l);
            g.drawRect (pad, pressed == l ? 3 : 2);
            if (levels[l] > 0.0f)
            {
                const int fill = juce::roundToInt (levels[l] * (float) (pad.getHeight() - 6));
                g.fillRect (pad.reduced (3).removeFromBottom (juce::jmax (2, fill)));
            }
            const auto name = nameArea (l);
            if (ons[l]) { g.fillRect (name); g.setColour (paper); }
            else g.drawRect (name, 1);
            g.setFont (font (12.0f));
            g.drawText (err::laneName (l), name.reduced (6, 0), juce::Justification::centredLeft, false);
            g.setColour (ink);

            for (int s = 0; s < n; ++s)
            {
                const auto c = cell (l, s);
                const int level = err::PatternBank::level (c);
                const bool tied = s > 0 && err::PatternBank::tied (c) && err::PatternBank::level (cell (l, s - 1)) > 0;
                const bool next = s + 1 < n && err::PatternBank::tied (cell (l, s + 1)) && level > 0;
                const int x0 = stepX (s) + (tied ? 0 : 2), x1 = stepX (s + 1) - (next ? 0 : 1);
                const auto box = juce::Rectangle<int> (x0, y + 2, x1 - x0, rowHeight - 4);
                if (level > 0)
                {
                    const int hgt = juce::jmax (3, juce::roundToInt ((float) (level * box.getHeight()) / 100.0f));
                    g.setColour (ons[l] ? ink : faint);
                    g.fillRect (box.withTop (box.getBottom() - hgt));
                    g.fillRect (box.getX(), box.getY(), box.getWidth(), 1);
                    if (! tied) g.fillRect (box.getX(), box.getY(), 1, box.getHeight());
                    if (! next) g.fillRect (box.getRight() - 1, box.getY(), 1, box.getHeight());
                    if (s == play && levels[l] > 0.0f)
                    {
                        g.setColour (paper);
                        g.fillRect (box.getCentreX() - 2, box.getBottom() - 6, 4, 4);
                    }
                    g.setColour (ink);
                }
                else
                {
                    if (s % 4 == 0) g.fillRect (box.getX(), box.getCentreY() - 2, 1, 5);
                    g.fillRect (box.getCentreX(), box.getCentreY(), 1, 1);
                    // a random error on an empty step
                    if (s == play && levels[l] > 0.0f)
                    {
                        g.setFillType (dither());
                        g.fillRect (box);
                        g.setColour (ink);
                    }
                }
                if (hover.x == s && hover.y == l && drag == Drag::None)
                    g.drawRect (juce::Rectangle<int> (stepX (s) + 2, y + 2, stepX (s + 1) - stepX (s) - 3, rowHeight - 4), 1);
            }
            g.fillRect (headerWidth, y + rowHeight - 1, getWidth() - headerWidth, 1);
        }
    }

    // output under the steps
    const auto area = juce::Rectangle<int> (headerWidth, bottom + 4, getWidth() - headerWidth - 1, scopeHeight);
    g.setFont (font (10.0f));
    g.drawText ("OUTPUT", 1, area.getY(), headerWidth - 10, 12, juce::Justification::centredLeft, false);
    if (d.playing.load()) g.drawText ("SONG", 1, area.getY() + 14, headerWidth - 10, 12, juce::Justification::centredLeft, false);
    else g.drawText ("FREE RUN", 1, area.getY() + 14, headerWidth - 10, 12, juce::Justification::centredLeft, false);
    const float phase = d.phase.load();
    const int mid = area.getCentreY(), half = scopeHeight / 2 - 1;
    for (int x = 0; x < area.getWidth(); ++x)
    {
        const float t = (float) x / (float) area.getWidth();
        const int bin = juce::jlimit (0, err::Display::kScope - 1, (int) (t * err::Display::kScope));
        const int top = mid - juce::roundToInt (juce::jlimit (0.0f, 1.0f, d.hi[bin].load()) * (float) half);
        const int low = mid - juce::roundToInt (juce::jlimit (-1.0f, 0.0f, d.lo[bin].load()) * (float) half);
        if (d.hurt[bin].load() != 0) g.fillRect (area.getX() + x, top, 1, low - top + 1);
        else   // clean sound: only the outline
        {
            g.fillRect (area.getX() + x, top, 1, 1);
            if (low != top) g.fillRect (area.getX() + x, low, 1, 1);
            if ((x & 3) == 0 && low - top > 4) g.fillRect (area.getX() + x, mid, 1, 1);
        }
    }
    const int px = area.getX() + (int) (phase * (float) area.getWidth());
    g.setColour (paper);
    g.fillRect (px, area.getY(), 7, area.getHeight());
    g.setColour (ink);
    g.fillRect (px, area.getY(), 2, area.getHeight());
}

// ---- DiscView -----------------------------------------------------------------------------

namespace
{
constexpr int discPixel = 2;      // drawn small and enlarged, like an icon of the time
constexpr int captionHeight = 18;
} // namespace

void DiscView::tick()
{
    constexpr float pi = juce::MathConstants<float>::pi;
    const int size = (juce::jmin (getWidth(), getHeight() - captionHeight - 4) / discPixel - 8) | 1;
    if (size < 16) return;
    if (! image.isValid() || image.getWidth() != size) image = juce::Image (juce::Image::RGB, size, size, true, juce::SoftwareImageType());

    auto& d = proc.engine.display;
    busy = false;
    for (auto& l : d.level) busy = busy || l.load() > 0.0f;
    // it turns slowly, shakes on a skip and stops when the driver hangs
    if (d.level[err::Skip].load() > 0.0f) angle += (shake = ! shake) ? -0.22f : 0.18f;
    else if (d.level[err::Hang].load() <= 0.0f) angle += 0.05f;
    angle = std::fmod (angle + 2.0f * pi, 2.0f * pi);

    const float c = (float) (size / 2), rim = c + 0.3f, hub = c * 0.34f, hole = c * 0.13f;
    {
        juce::Image::BitmapData px (image, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
            {
                const float dx = (float) x - c, dy = (float) y - c, r = std::sqrt (dx * dx + dy * dy);
                bool black = (r <= rim && r > rim - 1.6f) || std::abs (r - hub) < 0.6f || std::abs (r - hole) < 0.6f;
                if (r > hub + 4.0f && r < rim - 5.0f)   // two reflections, opposite each other
                    black = std::fmod (std::atan2 (dy, dx) - angle + 4.0f * pi, pi) < 0.24f;
                px.setPixelColour (x, y, black ? ink : paper);
            }
    }
    repaint();
}

void DiscView::paint (juce::Graphics& g)
{
    g.fillAll (paper);
    if (! image.isValid()) return;
    const int w = image.getWidth() * discPixel, top = (getHeight() - w - captionHeight - 4) / 2;
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImage (image, (getWidth() - w) / 2, top, w, w, 0, 0, image.getWidth(), image.getHeight());

    // the name under the icon, selected while something is going wrong
    const juce::String name ("Audio CD 1");
    const int tw = juce::GlyphArrangement::getStringWidthInt (font (12.0f), name) + 10;
    const auto box = juce::Rectangle<int> (tw, captionHeight - 2).withCentre ({ getWidth() / 2, top + w + 4 + captionHeight / 2 });
    g.setColour (ink);
    if (busy) { g.fillRect (box); g.setColour (paper); }
    g.setFont (font (12.0f));
    g.drawText (name, box, juce::Justification::centred, false);
}

// ---- ErrorLog -------------------------------------------------------------------------------

ErrorLog::ErrorLog (SqrtErrorProcessor& p) : proc (p)
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);
    for (int l = 0; l < err::kNumLanes; ++l) seen[l] = proc.engine.display.events[l].load();
    lostSamples = proc.engine.lostSamples();
    lostFrames = proc.engine.lostFrames();
    lines.add ("No errors yet");
}

juce::String ErrorLog::describe (int lane) const
{
    auto text = [this] (const char* id) { return proc.param (id).getCurrentValueAsText(); };
    switch (lane)
    {
        case err::Signal:  return "Not music: " + text ("sig_mode");
        case err::Shuffle: return "Blocks out of order, " + text ("shuf_slice");
        case err::Repeat:  return "Buffer repeats, " + text ("rep_size");
        case err::Spin:    return "Motor: " + text ("spin_mode");
        case err::Skip:    return "Track lost, back " + juce::String (juce::jmax (1, proc.engine.skippedTracks()));
        case err::Hang:    return "Driver hung at " + text ("hang_buffer");
        case err::Scratch: return "Scratch, " + text ("scr_damage");
        case err::Codec:   return "Codec down to " + text ("cod_kbps") + "bps";
        default:           return "Wrong data: " + text ("data_mode");
    }
}

void ErrorLog::tick()
{
    bool changed = false;
    for (int l = 0; l < err::kNumLanes; ++l)
    {
        const auto now = proc.engine.display.events[l].load();
        if (now == seen[l]) continue;
        total += now - seen[l];
        seen[l] = now;
        lines.add (describe (l));
        changed = true;
    }
    while (lines.size() > 40) lines.remove (0);
    const auto ls = proc.engine.lostSamples(), lf = proc.engine.lostFrames();
    changed = changed || ls != lostSamples || lf != lostFrames;
    lostSamples = ls;
    lostFrames = lf;
    if (changed) repaint();
}

void ErrorLog::paint (juce::Graphics& g)
{
    g.fillAll (paper);
    g.setColour (ink);
    const int counters = 48;
    auto r = getLocalBounds();
    auto c = r.removeFromBottom (counters);
    g.fillRect (c.getX(), c.getY(), c.getWidth(), 1);
    c.removeFromTop (4);
    g.setFont (font (11.0f));
    auto count = [&] (const char* name, juce::uint32 v)
    {
        auto line = c.removeFromTop (14);
        g.drawText (name, line, juce::Justification::centredLeft, false);
        g.drawText (juce::String (v % 100000000u), line, juce::Justification::centredRight, false);
    };
    count ("Errors", total);
    count ("Samples lost (C2)", lostSamples);
    count ("Codec frames lost", lostFrames);

    constexpr int lineHeight = 15;
    const int fit = (r.getHeight() - 2) / lineHeight;
    const int from = juce::jmax (0, lines.size() - fit);
    for (int i = from; i < lines.size(); ++i)
    {
        const auto line = juce::Rectangle<int> (0, (i - from) * lineHeight, getWidth(), lineHeight);
        const bool newest = i == lines.size() - 1;
        if (newest) { g.setColour (ink); g.fillRect (line); }
        g.setColour (newest ? paper : ink);
        g.drawText (lines[i], line.reduced (4, 0), juce::Justification::centredLeft, true);
    }
}
