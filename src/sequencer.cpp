#include "sequencer.h"

namespace err
{
namespace
{
struct Div { double beats; const char* name; };
const Div divs[kNumDivs] = { { 4.0, "1 bar" }, { 2.0, "1/2" }, { 1.0, "1/4" }, { 2.0 / 3, "1/4T" }, { 0.5, "1/8" }, { 1.0 / 3, "1/8T" },
                             { 0.25, "1/16" }, { 1.0 / 6, "1/16T" }, { 0.125, "1/32" }, { 1.0 / 12, "1/32T" }, { 0.0625, "1/64" }, { 0.03125, "1/128" } };

uint64_t hashOf (const Params& p, int lane, int64_t step, uint32_t pass, int what)
{
    if (p.lock > 0) { step = floorMod (step, (int64_t) p.lock * p.steps); pass = 0; }
    uint64_t h = mix64 ((uint64_t) p.seed * 1000003ull + (uint64_t) (lane * 64 + what));
    h = mix64 (h ^ (uint64_t) step);
    return pass != 0 ? mix64 (h + pass) : h;
}
float unit (uint64_t h) { return (float) (h >> 40) * (1.0f / 16777216.0f); }
} // namespace

double divBeats (int i) { return divs[std::clamp (i, 0, kNumDivs - 1)].beats; }
const char* divName (int i) { return divs[std::clamp (i, 0, kNumDivs - 1)].name; }

const char* laneName (int lane)
{
    static const char* const n[] = { "Signal", "Shuffle", "Repeat", "Spin", "Skip", "Hang", "Scratch", "Codec", "Data" };
    return lane >= 0 && lane < kNumLanes ? n[lane] : "";
}

void PatternBank::setLane (int p, int lane, const char* text)
{
    int s = 0;
    uint8_t prev = 0;
    for (; *text != 0 && s < kMaxSteps; ++text)
    {
        if (*text == ' ') continue;
        uint8_t c = 0;
        if (*text >= '1' && *text <= '9') c = (uint8_t) ((*text - '0') * 100 / 9);
        else if (*text == '-' && prev != 0) c = (uint8_t) ((prev & 0x7f) | kTie);
        set (p, lane, s++, c);
        prev = c;
    }
    for (; s < kMaxSteps; ++s) set (p, lane, s, 0);
}

int64_t Sequencer::stepAt (double beat, const Params& p)
{
    const double pos = beat / (2.0 * p.stepBeats);
    const double pair = std::floor (pos);
    return (int64_t) pair * 2 + ((pos - pair) * 2.0 >= 1.0 + 0.6 * p.swing ? 1 : 0);
}

double Sequencer::stepStart (int64_t step, const Params& p)
{
    return ((double) step + ((step & 1) != 0 ? 0.6 * p.swing : 0.0)) * p.stepBeats;
}

int Sequencer::patternAt (int64_t step, const Params& p)
{
    if (p.chain <= 1) return p.pattern;
    return (int) ((p.pattern + floorMod (floorDiv (step, p.steps), p.chain)) % kNumPatterns);
}

Gate Sequencer::gate (const PatternBank& bank, const Params& p, int lane, int64_t step, uint32_t pass)
{
    Gate g;
    if (! p.on[lane]) return g;
    const int pat = patternAt (step, p);
    const int idx = (int) floorMod (step, p.steps);
    const uint8_t cell = bank.get (pat, lane, idx);
    if (PatternBank::level (cell) > 0)
    {
        int head = idx;
        while (head > 0 && PatternBank::tied (bank.get (pat, lane, head)) && PatternBank::level (bank.get (pat, lane, head - 1)) > 0) --head;
        const int64_t start = step - (idx - head);
        if (unit (hashOf (p, lane, start, pass, 0)) < p.chance[lane])
        {
            g.on = true;
            g.level = (float) PatternBank::level (cell) * 0.01f;
            g.id = start * 2;
            g.seed = (uint32_t) hashOf (p, lane, start, pass, 1);
            return g;
        }
    }
    if (p.errors > 0.0f && lane != Signal)   // random errors break the sound, they do not add new ones
    {
        // up to 4 steps long; a full knob keeps each lane busy about half of the time
        const float prob = p.errors * p.errors * 0.3f * p.chance[lane];
        for (int back = 0; back < 4; ++back)
        {
            const int64_t s = step - back;
            if (unit (hashOf (p, lane, s, pass, 2)) >= prob) continue;
            const int len = 1 + (int) (unit (hashOf (p, lane, s, pass, 3)) * 4.0f);
            if (back >= len) break;
            g.on = true;
            g.level = 0.4f + 0.6f * unit (hashOf (p, lane, s, pass, 4));
            g.id = s * 2 + 1;
            g.seed = (uint32_t) hashOf (p, lane, s, pass, 5);
            break;
        }
    }
    return g;
}
} // namespace err
