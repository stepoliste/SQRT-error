#pragma once
#include "params.h"
#include <atomic>

namespace err
{
// 8 patterns x 9 lanes x 32 steps. A cell is 0 (empty) or level 1..100, plus a tie flag: a tied cell
// continues the error of the previous step instead of starting a new one. Written by the GUI, read
// by the audio thread.
class PatternBank
{
public:
    static constexpr uint8_t kTie = 0x80;
    PatternBank() { clear(); }
    uint8_t get (int p, int lane, int step) const { return cells[p][lane][step].load (std::memory_order_relaxed); }
    void set (int p, int lane, int step, uint8_t v) { cells[p][lane][step].store (v, std::memory_order_relaxed); }
    static int level (uint8_t c) { return c & 0x7f; }
    static bool tied (uint8_t c) { return (c & kTie) != 0; }
    void clear() { for (int p = 0; p < kNumPatterns; ++p) clear (p); }
    void clear (int p) { for (int l = 0; l < kNumLanes; ++l) for (int s = 0; s < kMaxSteps; ++s) set (p, l, s, 0); }
    // "9..5-..." : digit = new error at that strength (9 = full), '-' = tied to the previous one, else empty
    void setLane (int p, int lane, const char* text);

private:
    std::atomic<uint8_t> cells[kNumPatterns][kNumLanes][kMaxSteps];
};

struct Gate
{
    bool on = false;
    float level = 0.0f;
    int64_t id = 0;       // changes when a new error starts
    uint32_t seed = 1;    // for the random choices inside this error
};

// Stateless: the gate of any lane at any step is a pure function of the step number, so stages with
// different latencies ask for their own moment in time and a bounce always sounds the same.
class Sequencer
{
public:
    static int64_t stepAt (double beat, const Params&);
    static double stepStart (int64_t step, const Params&);
    static int patternAt (int64_t step, const Params&);
    static Gate gate (const PatternBank&, const Params&, int lane, int64_t step, uint32_t pass);
};
} // namespace err
