#pragma once
#include "params.h"
#include "sequencer.h"

namespace err
{
// What a stage knows about the moment it is processing.
struct Clock
{
    double sampleRate = 44100.0;
    double samplesPerBeat = 22050.0;
    double beat = 0.0;                // musical time of the first sample of the segment
    double revSamples = 8000.0;       // one turn of the disc
    int fade = 0;                     // crossfade in samples
    int os = 1;                       // 1 at 44.1/48 kHz, 2 at 88.2/96, 4 at 176/192
};

// A stage that reads its own past: a playhead that can jump, with a crossfade on every jump. With no
// error running it returns the input sample for sample.
class HeadStage
{
public:
    virtual ~HeadStage() = default;
    void prepare (double sampleRate, double seconds);
    void process (Frame* io, int n, const Gate&, const Params&, const Clock&);
    bool isLive() const { return live && fadePos >= fadeLen; }

protected:
    struct Head { double pos = 0.0, speed = 1.0; float gain = 1.0f; };
    virtual void start (const Gate&, const Params&, const Clock&) = 0;
    virtual void tick (const Gate&, const Params&, const Clock&, int offset) = 0;   // before each sample, moves the head
    virtual double needed() const { return now(); }   // oldest position the running error still reads

    void jump (double pos, double speed, float gain, int fade);
    double now() const { return (double) ring.newest(); }

    Ring ring;
    Head cur;
    Rng rng;
    int64_t age = 0;   // samples since the error started

private:
    Frame readHead (Head& h);
    Head old;
    bool live = true, wasOn = false, residual = false;
    int64_t lastId = 0;
    int fadePos = 0, fadeLen = 0;
    Frame last {}, res {};
};

class ShuffleStage : public HeadStage
{
    void start (const Gate&, const Params&, const Clock&) override;
    void tick (const Gate&, const Params&, const Clock&, int) override;
    int64_t slice = 0;
};

class RepeatStage : public HeadStage
{
    void start (const Gate&, const Params&, const Clock&) override;
    void tick (const Gate&, const Params&, const Clock&, int) override;
    double needed() const override { return origin; }
    double origin = 0.0, len = 0.0, left = 0.0, semis = 0.0;
    float gain = 1.0f;
};

class SpinStage : public HeadStage
{
    void start (const Gate&, const Params&, const Clock&) override;
    void tick (const Gate&, const Params&, const Clock&, int) override;
    double needed() const override { return cur.pos; }
    double phase = 0.0;
};

class SkipStage : public HeadStage
{
    void start (const Gate&, const Params&, const Clock&) override;
    void tick (const Gate&, const Params&, const Clock&, int) override;
    double needed() const override { return landing; }
    void hit (const Gate&, const Params&, const Clock&);
    double scratchAt = 0.0, landing = 0.0;
    int64_t left = 0;
    int seek = 0, seekLen = 0;
public:
    std::atomic<int> tracks { 0 };   // last jump, for the display
};

// The stuck audio buffer. Left and right loop on their own so SPREAD can detune them.
class HangStage
{
public:
    void prepare (double sampleRate, double seconds);
    void process (Frame* io, int n, const Gate&, const Params&, const Clock&);

private:
    struct Loop { double start = 0.0, prevStart = 0.0, len = 512.0, prevLen = 512.0, t = 0.0; float gain = 1.0f, prevGain = 1.0f; };
    float run (Loop&, int ch, const Gate&, const Params&, const Clock&);
    Ring ring;
    Rng rng;
    Loop loop[2];
    Gate held;   // still used while the stage fades out
    bool wasOn = false;
    int64_t lastId = 0;
    float wet = 0.0f;
    Frame res {}, last {};
    float resGain = 0.0f;
};
} // namespace err
