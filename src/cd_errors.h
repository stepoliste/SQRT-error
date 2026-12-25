#pragma once
#include "heads.h"

namespace err
{
// Where the scratches are on the disc, 0..1 of a turn. The first is always at 0.
double scratchAngle (int hit, int hits, int seed);

// Which samples of a damaged CD come out wrong. Models the real chain of the Red Book player:
// 6 stereo samples per frame, 28 symbols spread over 109 frames (delay lines of 4 frames each), even
// and odd samples kept apart, C1 flags broken frames, C2 repairs up to 4 flagged symbols per word.
class CircMap
{
public:
    static constexpr int kSymbols = 28, kDelay = 4, kHistory = 256;
    void reset();
    // feeds one disc frame; fills the error flags of 6 stereo samples: bit 0 = low byte lost, bit 1 = high byte
    void push (bool broken, uint8_t outL[6], uint8_t outR[6]);
    int lostSymbols() const { return lost; }   // of the last word, after C2

private:
    bool bad[kHistory] {};
    uint32_t oddHistory[3] {};
    int64_t frame = 0;
    int lost = 0;
};

// Scratches and dirt on the disc, then the concealment of the player.
class ScratchStage
{
public:
    static constexpr int kLookahead = 64;   // CD samples
    void prepare (double sampleRate, int os);
    void process (Frame* io, int n, const Gate&, const Params&, const Clock&);
    int latency() const { return kLookahead * os; }
    std::atomic<uint32_t> lostSamples { 0 };   // running count of samples C2 could not repair

private:
    float conceal (int ch, int64_t i, Conceal mode);
    float sample (int ch, int64_t i) const { const Frame f = ring.at (i); return ch == 0 ? f.l : f.r; }
    uint8_t flag (int ch, int64_t i) const { return flags[ch][(size_t) (i & flagMask)]; }

    Ring ring;
    CircMap circ;
    Rng rng;
    std::vector<uint8_t> flags[2];
    int64_t flagMask = 0;
    int os = 1, inFrame = 0;
    double angle = 0.0;
    int burst = 0;          // broken frames still to come
    int nextHit = 0;
    bool wasOn = false;
    int64_t lastId = 0;
    int quiet = 1 << 20;    // samples since the last flag: lets the clean path skip all the work
    float good[2] {}, held[2] {}, env = 0.0f;
    int run[2] {};
    int64_t nextGood[2] {};
};
} // namespace err
