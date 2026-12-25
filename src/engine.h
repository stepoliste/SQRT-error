#pragma once
#include "cd_errors.h"
#include "codec.h"
#include "data_errors.h"
#include "signals.h"

namespace err
{
struct HostTime
{
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

// Everything the editor shows, written by the audio thread.
struct Display
{
    static constexpr int kScope = 384;
    std::atomic<int> step { 0 };              // inside the pattern
    std::atomic<int> pattern { 0 };           // the one that is playing
    std::atomic<float> phase { 0.0f };        // 0..1 through the pattern
    std::atomic<float> disc { 0.0f };         // angle, 0..1
    std::atomic<float> level[kNumLanes] {};   // 0 = idle
    std::atomic<uint32_t> events[kNumLanes] {};
    std::atomic<float> lo[kScope] {}, hi[kScope] {};
    std::atomic<uint8_t> hurt[kScope] {};     // an error was running there
    std::atomic<bool> playing { false };
};

class Engine
{
public:
    void prepare (double sampleRate, int maxBlock);
    void reset();
    int latencySamples() const { return scratch.latency() + codec.latency(); }
    void setParams (const Params& p) { params = p; }
    void process (float* left, float* right, int n, const HostTime&);

    // played by hand: MIDI notes or the pads of the editor
    void hold (int lane, bool down, float level = 1.0f);
    void releaseAll();

    PatternBank patterns;
    Display display;
    uint32_t lostSamples() const { return scratch.lostSamples.load (std::memory_order_relaxed); }
    uint32_t lostFrames() const { return codec.lostFrames.load (std::memory_order_relaxed); }
    int skippedTracks() const { return skip.tracks.load (std::memory_order_relaxed); }

private:
    void chunk (Frame* io, int n, double beat);
    Gate gateAt (int lane, double beat) const;
    template <typename Fn> void segments (int lane, double beat, int n, Fn&& fn) const;
    void master (Frame* wet, int n, double beat);

    Params params;
    double sr = 44100.0;
    int os = 1;
    SignalStage signal;
    ShuffleStage shuffle;
    RepeatStage repeat;
    SpinStage spin;
    SkipStage skip;
    HangStage hang;
    ScratchStage scratch;
    CodecStage codec;
    DataStage data;

    Ring dry, gen;
    Clock clock;
    struct Held { bool down = false; bool byParam = false; float level = 1.0f; int64_t id = 0; } held[kNumLanes];
    int64_t holdCount = 0;
    double freeBeat = 0.0, expected = 0.0;
    bool wasPlaying = false;
    uint32_t pass = 0;
    double disc = 0.0;
    float mixNow = 1.0f, gainNow = 1.0f, widthNow = 1.0f, genNow = 0.0f, onlyNow = 1.0f;
    struct Svf { float s1[2] {}, s2[2] {}; } low[1], high[1];
    float genHp[2] {};
    int scopeBin = -1;
    float scopeLo = 0.0f, scopeHi = 0.0f;
    bool scopeHurt = false;
    int64_t shownId[kNumLanes] {};
    std::vector<Frame> work;
};
} // namespace err
