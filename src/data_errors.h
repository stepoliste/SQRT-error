#pragma once
#include "heads.h"

namespace err
{
// Right samples, wrong format: too few bits, flipped bits, overflow, swapped bytes, mu-law read as
// linear, XOR with the past.
class DataStage
{
public:
    void prepare() { held = {}; phase = 1.0; wet = env = 0.0f; before[0] = before[1] = 0; wasOn = false; }
    void process (Frame* io, int n, const Gate&, const Params&, const Clock&);

private:
    float convert (float x, int ch, const Params&, float amount);
    Rng rng;
    Frame held {};
    double phase = 1.0;
    float wet = 0.0f, env = 0.0f, level = 1.0f;
    int before[2] {};
    bool wasOn = false;
    int64_t lastId = 0;
};
} // namespace err
