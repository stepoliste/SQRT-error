#pragma once
#include "heads.h"

namespace err
{
// The machine's own sounds, in place of the input: one-sample clicks, pure tones, white noise,
// impulse trains and raw data read as audio.
class SignalStage
{
public:
    void prepare() { left = 0; wasOn = false; on = gain = 0.0f; }
    void process (Frame* io, int n, const Gate&, const Params&, const Clock&);

private:
    void fire (const Gate&, const Params&, const Clock&, bool first);
    float bit (Frame input);
    Rng rng;
    SignalMode mode = SignalMode::Click;
    bool wasOn = false;
    int64_t lastId = 0, slot = 0, left = 0, length = 0, played = 0;
    double phase[2] {}, freq = 1000.0;
    float on = 0.0f, gain = 0.0f, panL = 1.0f, panR = 1.0f, sampled[2] {};
    uint32_t word = 0, words = 0, wordSeed = 1;
    int bitsLeft = 0;
};
} // namespace err
