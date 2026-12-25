#pragma once
#include "heads.h"

namespace err
{
// Sine-window MDCT, hop N, block 2N (N a power of two).
class Mdct
{
public:
    void prepare (int n);
    int size() const { return N; }
    void forward (const float* in2N, float* outN);    // windowed
    void inverse (const float* inN, float* out2N);    // windowed, overlap-add gives back the input

private:
    void fft (bool inverse);
    int N = 0;
    std::vector<float> window, re, im, cosT, sinT, preC, preS, postC, postS;
    std::vector<int> rev;
};

// A perceptual codec with everything that can go wrong with it: starved of bits (quantisation noise
// at the masking threshold, bands that go missing), lost frames hidden by repeating the last one,
// and corrupt frames decoded anyway.
class CodecStage
{
public:
    static constexpr int kLatency = 1024;     // at 44.1/48 kHz, for every frame size (2 x 512)
    void prepare (double sampleRate, int os);
    // `at` returns the gate at a time offset (samples) from the first output sample
    template <typename GateAt>
    void process (Frame* io, int n, const Gate& now, const Params& p, const Clock& c, GateAt&& at)
    {
        for (int i = 0; i < n; ++i)
        {
            in.push (io[i]);
            const int size = p.codFrame * os;
            if (++fill >= size)
            {
                // this frame will be heard from latency - 2N samples from now
                const double from = (double) (latency() - 2 * size + i);
                Gate g = at (from + size * 0.5);
                if (! g.on) g = at (from + size);
                if (! g.on) g = at (from + size * 1.5);
                frame (size, g, p);
                fill = 0;
            }
            io[i] = output (now, c.fade);
        }
    }
    int latency() const { return kLatency * os; }
    std::atomic<uint32_t> lostFrames { 0 };

private:
    void frame (int size, const Gate&, const Params&);
    void quantise (std::vector<float>& a, std::vector<float>& b, double bits, double kbps);
    void garble (float amount);
    Frame output (const Gate&, int fade);

    double sr = 44100.0;
    int os = 1, fill = 0;
    Ring in, wetRing;
    Mdct mdct[4];
    std::vector<float> spec[2], prev[2], block, time;
    std::vector<int> edges;
    int edgesFor = 0;
    Rng rng;
    int64_t lastId = -1;
    int lossRun = 0;
    float hold = 1.0f, wet = 0.0f;
};
} // namespace err
