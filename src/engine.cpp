#include "engine.h"

namespace err
{
namespace { constexpr int kChunk = 256; }

void Engine::prepare (double sampleRate, int)
{
    sr = sampleRate;
    os = sampleRate > 150000.0 ? 4 : sampleRate > 70000.0 ? 2 : 1;
    // each stage keeps its own past; sizes round up to a power of two
    shuffle.prepare (sr, 9.0);
    repeat.prepare (sr, 5.0);
    spin.prepare (sr, 9.0);
    skip.prepare (sr, 5.0);
    hang.prepare (sr, 2.5);
    scratch.prepare (sr, os);
    codec.prepare (sr, os);
    data.prepare();
    signal.prepare();
    dry.prepare (latencySamples() + 2 * kChunk);
    gen.prepare ((int64_t) (sr * 10.0));
    work.assign (kChunk, Frame {});
    reset();
}

void Engine::reset()
{
    freeBeat = expected = 0.0;
    wasPlaying = false;
    pass = 0;
    for (auto& f : low) f = {};
    for (auto& f : high) f = {};
    genHp[0] = genHp[1] = 0.0f;
    mixNow = params.mix;
    gainNow = params.outGain;
    widthNow = params.width;
    genNow = params.genAmount;
    onlyNow = params.errorsOnly ? 0.0f : 1.0f;
    for (auto& s : shownId) s = -1;
}

void Engine::hold (int lane, bool down, float level)
{
    if (lane < 0 || lane >= kNumLanes) return;
    auto& h = held[lane];
    if (down) { h.id = -(++holdCount) * 4 - 1000000000000ll; h.level = clampf (level, 0.05f, 1.0f); }
    h.down = down;
    h.byParam = false;
}

void Engine::releaseAll() { for (auto& h : held) h.down = false; }

Gate Engine::gateAt (int lane, double beat) const
{
    const auto& h = held[lane];
    if (h.down) return { true, h.level, h.id, (uint32_t) mix64 ((uint64_t) h.id) };
    return Sequencer::gate (patterns, params, lane, Sequencer::stepAt (beat, params), pass);
}

// Cuts n samples at the step boundaries seen by a stage that is `beat` far in the song.
template <typename Fn>
void Engine::segments (int lane, double beat, int n, Fn&& fn) const
{
    int from = 0;
    while (from < n)
    {
        const double b = beat + from / clock.samplesPerBeat;
        const int64_t step = Sequencer::stepAt (b + 1.0e-9, params);
        const double next = Sequencer::stepStart (step + 1, params);
        const int len = std::clamp ((int) std::ceil ((next - b) * clock.samplesPerBeat - 1.0e-4), 1, n - from);
        fn (from, len, b, gateAt (lane, b + 1.0e-9));
        from += len;
    }
}

void Engine::process (float* left, float* right, int n, const HostTime& host)
{
    const double bpm = clampd (host.bpm > 0 ? host.bpm : 120.0, 20.0, 400.0);
    clock.sampleRate = sr;
    clock.samplesPerBeat = sr * 60.0 / bpm;
    clock.os = os;
    clock.fade = (int) (params.click * 0.001 * sr);
    clock.revSamples = params.revBeats > 0.0 ? params.revBeats * clock.samplesPerBeat
                                             : 2.0 * M_PI * params.radius / 1250.0 * sr;   // 1.25 m/s
    clock.revSamples = clampd (clock.revSamples, 64.0, 4.0 * sr);

    double beat = host.playing ? host.ppq : freeBeat;
    if (host.playing)
    {
        if (! wasPlaying) pass = 0;
        else if (beat < expected - 0.05) ++pass;   // the song looped: new random errors unless LOCK is on
    }
    wasPlaying = host.playing;

    for (int lane = 0; lane < kNumLanes; ++lane)
    {
        auto& h = held[lane];
        if (params.trig[lane] && ! h.down) { hold (lane, true); h.byParam = true; }
        else if (! params.trig[lane] && h.down && h.byParam) h.down = false;
    }

    for (int from = 0; from < n; from += kChunk)
    {
        const int len = std::min (kChunk, n - from);
        for (int i = 0; i < len; ++i)
        {
            const float l = left[from + i], r = right[from + i];
            work[(size_t) i] = { std::isfinite (l) ? l : 0.0f, std::isfinite (r) ? r : 0.0f };
        }
        chunk (work.data(), len, beat);
        for (int i = 0; i < len; ++i)
        {
            left[from + i] = work[(size_t) i].l;
            right[from + i] = work[(size_t) i].r;
        }
        beat += len / clock.samplesPerBeat;
    }
    expected = freeBeat = beat;
    display.playing.store (host.playing, std::memory_order_relaxed);
}

void Engine::chunk (Frame* io, int n, double beat)
{
    const int latency = latencySamples();

    // the last generation comes back in, on the beat
    const int64_t back = std::max<int64_t> ((int64_t) std::llround (params.genBeats * clock.samplesPerBeat) - latency, n);
    const float genStep = 1.0f / (0.02f * (float) sr);
    const float hp = (float) (2.0 * M_PI * 18.0 / sr);
    for (int i = 0; i < n; ++i)
    {
        dry.push (io[i]);
        genNow += clampf (params.genAmount - genNow, -genStep, genStep);
        if (genNow > 0.0f)
        {
            const int64_t at = gen.newest() + 1 + i - std::min (back, gen.size() - kChunk - 8);
            Frame g = at >= 0 ? gen.at (at) : Frame {};
            genHp[0] += hp * (g.l - genHp[0]);
            genHp[1] += hp * (g.r - genHp[1]);
            g = { std::tanh ((g.l - genHp[0]) * genNow), std::tanh ((g.r - genHp[1]) * genNow) };
            io[i] = io[i] + g;
        }
    }

    auto run = [&] (int lane, auto& stage, double at)
    {
        segments (lane, at, n, [&] (int from, int len, double b, const Gate& g)
        {
            Clock c = clock;
            c.beat = b;
            stage.process (io + from, len, g, params, c);
        });
    };
    run (Signal, signal, beat);
    run (Shuffle, shuffle, beat);
    run (Repeat, repeat, beat);
    run (Spin, spin, beat);
    run (Skip, skip, beat);
    run (Hang, hang, beat);
    run (Scratch, scratch, beat);

    const double late = beat - latency / clock.samplesPerBeat;
    segments (Codec, late, n, [&] (int from, int len, double b, const Gate& g)
    {
        codec.process (io + from, len, g, params, clock,
                       [&] (double samples) { return gateAt (Codec, b + samples / clock.samplesPerBeat); });
    });
    run (Data, data, late);
    master (io, n, late);

    disc += n / clock.revSamples;
    disc -= std::floor (disc);
    display.disc.store ((float) disc, std::memory_order_relaxed);
    const int64_t step = Sequencer::stepAt (late, params);
    display.step.store ((int) floorMod (step, params.steps), std::memory_order_relaxed);
    display.pattern.store (Sequencer::patternAt (step, params), std::memory_order_relaxed);
    for (int lane = 0; lane < kNumLanes; ++lane)
    {
        const Gate g = gateAt (lane, late);
        display.level[lane].store (g.on ? g.level : 0.0f, std::memory_order_relaxed);
        if (g.on && g.id != shownId[lane]) display.events[lane].fetch_add (1, std::memory_order_relaxed);
        shownId[lane] = g.on ? g.id : -1;
    }
}

void Engine::master (Frame* wet, int n, double beat)
{
    const float slew = 1.0f / (0.02f * (float) sr);
    const bool useLow = params.lowCut > 20.5f, useHigh = params.highCut < 19900.0f;
    const float gl = (float) std::tan (M_PI * std::min (0.45, params.lowCut / sr)), gh = (float) std::tan (M_PI * std::min (0.45, params.highCut / sr));
    static constexpr float k = 1.41421356f;   // static: MSVC cannot use a local constexpr in a capture-less lambda
    auto svf = [] (Svf& f, int ch, float x, float g, bool highpass)
    {
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float h = (x - (g + k) * f.s1[ch] - f.s2[ch]) * a1;
        const float b = g * h + f.s1[ch];
        f.s1[ch] = g * h + b;
        const float l = g * b + f.s2[ch];
        f.s2[ch] = g * b + l;
        return highpass ? h : l;
    };
    // transparent up to 0 dBFS, then a soft knee that ends at +3 dB
    auto safe = [] (float x) { const float a = std::abs (x); return a <= 1.0f ? x : std::copysign (1.0f + 0.41f * std::tanh ((a - 1.0f) / 0.41f), x); };

    const double cycle = params.steps * params.stepBeats;
    int i = 0;
    while (i < n)
    {
        // "errors only": is anything running now? checked every 16 samples and on every step
        const double b = beat + i / clock.samplesPerBeat + 1.0e-9;
        const double next = Sequencer::stepStart (Sequencer::stepAt (b, params) + 1, params);
        const int len = std::min (std::clamp ((int) std::ceil ((next - b) * clock.samplesPerBeat - 1.0e-4), 1, 16), n - i);
        bool any = false;
        for (int lane = 0; lane < kNumLanes && ! any; ++lane) any = gateAt (lane, b).on;
        const float onlyTarget = params.errorsOnly && ! any ? 0.0f : 1.0f;
        if (params.errorsOnly && gateAt (Signal, b).on) onlyNow = 1.0f;   // a click must not be faded in
        const float onlyStep = 1.0f / (float) std::max (48, clock.fade);

        const double ph = b / cycle - std::floor (b / cycle);
        const int bin = std::min (Display::kScope - 1, (int) (ph * Display::kScope));
        if (bin != scopeBin)
        {
            if (scopeBin >= 0)
            {
                display.lo[scopeBin].store (scopeLo, std::memory_order_relaxed);
                display.hi[scopeBin].store (scopeHi, std::memory_order_relaxed);
                display.hurt[scopeBin].store (scopeHurt ? 1 : 0, std::memory_order_relaxed);
            }
            scopeBin = bin;
            scopeLo = scopeHi = 0.0f;
            scopeHurt = false;
        }
        display.phase.store ((float) ph, std::memory_order_relaxed);
        scopeHurt = scopeHurt || any;

        for (int e = i + len; i < e; ++i)
        {
            Frame w = wet[i];
            if (useLow) w = { svf (low[0], 0, w.l, gl, true), svf (low[0], 1, w.r, gl, true) };
            if (useHigh) w = { svf (high[0], 0, w.l, gh, false), svf (high[0], 1, w.r, gh, false) };
            onlyNow += clampf (onlyTarget - onlyNow, -onlyStep, onlyStep);
            if (onlyNow < 1.0f) w = w * onlyNow;
            gen.push (w);

            widthNow += clampf (params.width - widthNow, -slew * 2.0f, slew * 2.0f);
            if (widthNow != 1.0f)
            {
                const float m = 0.5f * (w.l + w.r), s = 0.5f * (w.l - w.r) * widthNow;
                w = { m + s, m - s };
            }
            mixNow += clampf (params.mix - mixNow, -slew, slew);
            gainNow += clampf (params.outGain - gainNow, -slew * 4.0f, slew * 4.0f);
            if (mixNow < 1.0f)
            {
                const int64_t at = dry.newest() - (n - 1 - i) - latencySamples();
                w = (at >= 0 ? dry.at (at) : Frame {}) * (1.0f - mixNow) + w * mixNow;
            }
            w = { safe (w.l * gainNow), safe (w.r * gainNow) };
            wet[i] = w;
            scopeLo = std::min ({ scopeLo, w.l, w.r });
            scopeHi = std::max ({ scopeHi, w.l, w.r });
        }
    }
}
} // namespace err
