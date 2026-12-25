// Offline checks of the SQRT error engine. Prints PASS / FAIL, returns the number of failures.
#include "engine.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

using namespace err;

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (! ok) ++failures;
}
static std::string num (double v, int d = 2) { char b[64]; std::snprintf (b, sizeof b, "%.*f", d, v); return b; }

using Sig = std::vector<Frame>;

static Sig noise (size_t n, float amp = 0.5f)
{
    Rng r; r.seed (7);
    Sig s (n);
    for (auto& f : s) f = { r.bipolar() * amp, r.bipolar() * amp };
    return s;
}
static Sig sine (size_t n, double hz, double sr, float amp = 0.5f)
{
    Sig s (n);
    for (size_t i = 0; i < n; ++i) { const float v = amp * (float) std::sin (2 * M_PI * hz * (double) i / sr); s[i] = { v, v }; }
    return s;
}

// 120 bpm, song playing from beat 0
static Sig render (Engine& e, const Sig& in, double sr, int block, double bpm = 120.0, bool playing = true)
{
    std::vector<float> l (in.size()), r (in.size());
    for (size_t i = 0; i < in.size(); ++i) { l[i] = in[i].l; r[i] = in[i].r; }
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, in.size() - pos);
        HostTime t { bpm, (double) pos / sr * bpm / 60.0, playing };
        e.process (&l[pos], &r[pos], n, t);
    }
    Sig out (in.size());
    for (size_t i = 0; i < in.size(); ++i) out[i] = { l[i], r[i] };
    return out;
}
static std::unique_ptr<Engine> make (const Params& p, double sr)
{
    auto e = std::make_unique<Engine>();
    e->setParams (p);
    e->prepare (sr, 512);
    return e;
}

int main()
{
    const double sr = 48000.0;

    // ---- no errors: bit transparent ----
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        auto e = make ({}, rate);
        const auto in = noise ((size_t) rate);
        const auto out = render (*e, in, rate, 333);
        const size_t lat = (size_t) e->latencySamples();
        size_t diff = 0;
        for (size_t i = lat; i < in.size(); ++i) if (out[i].l != in[i - lat].l || out[i].r != in[i - lat].r) ++diff;
        check (diff == 0, "empty pattern is bit transparent at " + num (rate, 0) + " Hz, latency " + std::to_string (lat));
    }

    // ---- MDCT ----
    for (int n : { 64, 512 })
    {
        Mdct m;
        m.prepare (n);
        const auto in = noise ((size_t) n * 8);
        std::vector<float> x (2 * n), X (n), y (2 * n), out (in.size(), 0.0f);
        for (size_t at = 0; at + 2 * n <= in.size(); at += (size_t) n)
        {
            for (int i = 0; i < 2 * n; ++i) x[(size_t) i] = in[at + (size_t) i].l;
            m.forward (x.data(), X.data());
            m.inverse (X.data(), y.data());
            for (int i = 0; i < 2 * n; ++i) out[at + (size_t) i] += y[(size_t) i];
        }
        double worst = 0;
        for (size_t i = (size_t) n; i < in.size() - (size_t) n; ++i) worst = std::max (worst, (double) std::abs (out[i] - in[i].l));
        check (worst < 1e-5, "MDCT " + std::to_string (n) + " perfect reconstruction, error " + num (worst * 1e6, 3) + "e-6");
    }

    // ---- CIRC: what a burst of broken frames does ----
    {
        int repaired = 0, isolated = 0;
        for (int burst = 1; burst < 90; ++burst)
        {
            CircMap c;
            std::vector<uint8_t> l, r;
            for (int f = 0; f < 400; ++f)
            {
                uint8_t a[6], b[6];
                c.push (f >= 130 && f < 130 + burst, a, b);
                l.insert (l.end(), a, a + 6);
                r.insert (r.end(), b, b + 6);
            }
            size_t lost = 0, neighbours = 0;
            for (size_t i = 1; i < l.size(); ++i)
            {
                lost += (l[i] != 0) + (r[i] != 0);
                neighbours += (l[i] != 0 && l[i - 1] != 0) + (r[i] != 0 && r[i - 1] != 0);
            }
            if (lost == 0 && repaired == burst - 1) repaired = burst;
            if (neighbours == 0 && isolated == burst - 1) isolated = burst;
        }
        // Red Book: about 4000 bits (2.4 mm) repaired, about 12000 bits (7.7 mm) can be interpolated
        check (repaired >= 14 && repaired <= 17, "CIRC repairs bursts up to " + std::to_string (repaired) + " frames (" + num (repaired * 0.1633, 1) + " mm)");
        check (isolated >= 44 && isolated <= 56, "CIRC keeps losses isolated up to " + std::to_string (isolated) + " frames (" + num (isolated * 0.1633, 1) + " mm)");
    }

    // ---- scratch: small one inaudible, medium one interpolated, big one drops out ----
    {
        const auto in = sine ((size_t) sr * 2, 220, sr);
        double err2[3] {}, quiet[3] {};
        const float mm[3] { 2.2f, 7.0f, 25.0f };
        for (int k = 0; k < 3; ++k)
        {
            Params p;
            p.scrDamage = mm[k];
            auto e = make (p, sr);
            e->patterns.setLane (0, Scratch, "9---------------");
            const auto out = render (*e, in, sr, 512);
            const size_t lat = (size_t) e->latencySamples();
            for (size_t i = lat; i < in.size(); ++i) err2[k] = std::max (err2[k], (double) std::abs (out[i].l - in[i - lat].l));
            for (size_t i = lat + 200; i + 100 < in.size(); ++i)
                if (out[i].l == 0.0f && out[i + 1].l == 0.0f && out[i + 2].l == 0.0f) quiet[k] += 1;
        }
        check (err2[0] == 0.0, "2.2 mm scratch: fully repaired");
        check (err2[1] > 0.0 && err2[1] < 0.01, "7 mm scratch: interpolated, error " + num (err2[1], 5));
        check (quiet[2] > 200, "25 mm scratch: drops out for " + num (quiet[2] / sr * 1000, 1) + " ms in 2 s");
    }

    // ---- step timing: the first changed sample is the first sample of the step ----
    {
        Params p;
        p.dataBits = 2.0f;
        p.click = 0.0f;
        auto e = make (p, sr);
        e->patterns.setLane (0, Data, "...9............");
        const auto in = noise ((size_t) sr);
        const auto out = render (*e, in, sr, 100);
        const size_t lat = (size_t) e->latencySamples();
        size_t first = 0, last = 0;
        for (size_t i = lat; i < in.size(); ++i)
            if (out[i].l != in[i - lat].l) { if (first == 0) first = i - lat; last = i - lat; }
        const size_t step = (size_t) (sr / 8);
        check (first == 3 * step && last == 4 * step - 1, "step 4 starts at sample " + std::to_string (first) + " and ends at " + std::to_string (last));
    }

    // ---- repeat / skip / hang periods ----
    auto periodic = [&] (Params p, int lane, const char* cells, int period, int from, int to)
    {
        p.click = 0.0f;
        auto e = make (p, sr);
        e->patterns.setLane (0, lane, cells);
        const auto out = render (*e, noise ((size_t) (sr * 2)), sr, 512);
        const int lat = e->latencySamples();
        int wrong = 0;
        for (int i = from; i + period < to; ++i) if (out[(size_t) (i + lat)].l != out[(size_t) (i + lat + period)].l) ++wrong;
        return wrong;
    };
    {
        Params p;
        p.repSize = 0.125;
        check (periodic (p, Repeat, "....9-------....", 3000, 24000, 72000) == 0, "repeat 1/32 loops every 3000 samples");
        check (periodic (p, Repeat, "....7-------....", 1500, 24000, 72000) == 0, "a lower cell halves the size");
        p = {};
        p.radius = 30.0f;
        const int rev = (int) std::floor (2 * M_PI * 30.0 / 1250.0 * sr);
        check (periodic (p, Skip, "....9-------....", rev, 24000, 72000) == 0, "skip at 30 mm loops one turn, " + num (rev / sr * 1000, 1) + " ms");
        p.revBeats = 0.25;
        check (periodic (p, Skip, "....9-------....", 6000, 24000, 72000) == 0, "skip locked to 1/16 loops every 6000 samples");
        p = {};
        p.hangBuffer = 512;
        check (periodic (p, Hang, "....9-------....", 512, 24000, 72000) == 0, "hang repeats a 512 sample buffer");
    }

    // ---- signals, on a silent track ----
    {
        const Sig silence ((size_t) sr * 2);
        auto play = [&] (Params p, const char* cells)
        {
            p.click = 0.0f;
            p.errorsOnly = true;
            auto e = make (p, sr);
            e->patterns.setLane (0, Signal, cells);
            auto out = render (*e, silence, sr, 300);
            out.erase (out.begin(), out.begin() + e->latencySamples());
            return out;
        };
        Params p;
        p.sigLevel = 0.5f;
        auto out = play (p, "9...9...9...9...");
        int clicks = 0, wrong = 0;
        for (size_t i = 0; i < out.size(); ++i) if (out[i].l != 0.0f) { ++clicks; wrong += i % 24000 != 0 || out[i].l != 0.5f; }
        check (clicks == 4 && wrong == 0, "Signal clicks are one sample long, on the beat (" + std::to_string (clicks) + " in 2 s)");
        p.sigMode = SignalMode::Sine;
        p.sigPitch = 1000.0f;
        p.sigLength = 100.0f;
        out = play (p, "9-..............");
        double worst = 0;
        size_t last = 0;
        for (size_t i = 0; i < out.size(); ++i)
        {
            if (i < 4800) worst = std::max (worst, std::abs (out[i].l - 0.5 * std::sin (2 * M_PI * 1000.0 * (double) i / sr)));
            if (out[i].l != 0.0f) last = i;
        }
        check (worst < 1e-5 && last < 4800, "Signal sine is pure and stops after 100 ms (last sample " + std::to_string (last) + ")");
        for (auto m : { SignalMode::Noise, SignalMode::Pulse, SignalMode::Stream, SignalMode::Mixed })
        {
            p.sigMode = m;
            p.sigRate = 0.125;
            out = play (p, "9-------........");
            double during = 0, after = 0;
            for (size_t i = 0; i < out.size(); ++i) (i < 48000 ? during : after) += out[i].l * out[i].l;
            check (during > 0.5 && after == 0.0, "Signal mode " + std::to_string ((int) m) + " plays, then digital silence");
        }
    }

    // ---- soft jumps ----
    for (int lane : { Shuffle, Repeat, Spin, Skip, Hang })
    {
        Params p;
        p.click = 8.0f;
        p.repSize = 0.25; p.shufSlice = 0.25;
        p.spinMode = SpinMode::Back;
        p.spinTime = 0.5;
        p.hangBuffer = 2048;
        auto e = make (p, sr);
        e->patterns.setLane (0, lane, "..9-9...97--9...");
        const auto out = render (*e, sine ((size_t) sr * 4, 110, sr), sr, 512);
        double worst = 0;
        for (size_t i = 3000; i < out.size(); ++i) worst = std::max (worst, (double) std::abs (out[i].l - out[i - 1].l));
        const double slope = 0.5 * 2 * M_PI * 110 / sr;
        check (worst < slope * 2.5, std::string (laneName (lane)) + " with CLICK 8 ms has no hard edges (" + num (worst / slope) + " x the slope of the input)");
    }

    // ---- codec ----
    {
        auto snr = [&] (float kbps)
        {
            Params p;
            p.codKbps = kbps;
            p.click = 0.0f;
            auto e = make (p, sr);
            e->patterns.setLane (0, Codec, "9---------------");
            Sig in ((size_t) sr * 2);
            for (size_t i = 0; i < in.size(); ++i)
            {
                double v = 0;
                for (int h = 1; h < 20; ++h) v += std::sin (2 * M_PI * 131.0 * h * (double) i / sr + h * h) / h;
                in[i] = { (float) v * 0.2f, (float) v * 0.2f };
            }
            const auto out = render (*e, in, sr, 512);
            const size_t lat = (size_t) e->latencySamples();
            double s = 0, n = 0;
            for (size_t i = lat + 24000; i < in.size() - 100; ++i) { const double d = out[i].l - in[i - lat].l; s += in[i - lat].l * in[i - lat].l; n += d * d; }
            return 10 * std::log10 (s / (n + 1e-20));
        };
        const double a = snr (256), b = snr (48), c = snr (8);
        check (a > 25 && a > b + 4 && b > c + 4 && c > -1, "codec SNR " + num (a, 1) + " dB at 256 kbps, " + num (b, 1) + " at 48, " + num (c, 1) + " at 8");
    }

    // ---- same result for any block size, random errors included ----
    {
        Params p;
        p.errors = 0.9f;
        p.swing = 0.4f;
        p.codLoss = 0.3f; p.codGarble = 0.3f; p.scrDirt = 0.5f; p.skipDrift = 0.5f; p.hangCrackle = 0.5f;
        p.dataMode = DataMode::Flip; p.dataErrors = 0.5f; p.genAmount = 0.5f; p.genBeats = 1.0;
        const auto in = sine ((size_t) sr * 6, 220, sr);
        auto e1 = make (p, sr), e2 = make (p, sr);
        const auto a = render (*e1, in, sr, 64), b = render (*e2, in, sr, 1000);
        double worst = 0;
        for (size_t i = 0; i < in.size(); ++i) worst = std::max (worst, (double) std::abs (a[i].l - b[i].l));
        double changed = 0;
        const size_t lat = (size_t) e1->latencySamples();
        for (size_t i = lat; i < in.size(); ++i) changed += std::abs (a[i].l - in[i - lat].l) > 1e-3 ? 1 : 0;
        check (worst < 1e-3 && changed > sr, "random errors do not depend on the block size (difference " + num (worst, 6) + ", " + num (100 * changed / in.size(), 0) + "% changed)");
    }

    // ---- lock: the randomness repeats ----
    {
        Params p;
        p.errors = 0.7f;
        p.lock = 1;
        PatternBank bank;
        int differ = 0, on = 0, free = 0;
        for (int lane = 0; lane < kNumLanes; ++lane)
            for (int s = 0; s < 16; ++s)
            {
                const auto a = Sequencer::gate (bank, p, lane, 160 + s, 0), b = Sequencer::gate (bank, p, lane, 176 + s, 3);
                if (a.on != b.on || a.level != b.level || (a.on && a.seed != b.seed)) ++differ;
                on += a.on;
            }
        p.lock = 0;
        for (int lane = 0; lane < kNumLanes; ++lane)
            for (int s = 0; s < 16; ++s)
                free += Sequencer::gate (bank, p, lane, 160 + s, 0).on != Sequencer::gate (bank, p, lane, 176 + s, 0).on;
        check (differ == 0 && on > 5 && free > 5, "LOCK 1 repeats the same errors every pattern (" + std::to_string (on) + " of 144 cells busy)");
    }

    // ---- by hand ----
    {
        auto e = make ({}, sr);
        const auto in = noise (48000);
        render (*e, in, sr, 512, 120, false);
        e->hold (Hang, true, 1.0f);
        const auto out = render (*e, in, sr, 512, 120, false);
        int wrong = 0;
        for (size_t i = 10000; i < 40000; ++i) wrong += out[i].l != out[i + 512].l;
        e->hold (Hang, false);
        const auto after = render (*e, in, sr, 512, 120, false);
        const size_t lat = (size_t) e->latencySamples();
        for (size_t i = 5000; i < 40000; ++i) wrong += after[i].l != in[i - lat].l;
        check (wrong == 0, "a held pad works with the song stopped and lets go cleanly");
    }

    // ---- a held loop never wears out, even after its audio would have left the memory ----
    for (int lane : { Repeat, Skip, Hang })
    {
        Params p;
        p.click = 0.0f;
        p.revBeats = 0.25;
        auto e = make (p, sr);
        const auto in = noise ((size_t) sr * 2);
        render (*e, in, sr, 512, 120, false);
        e->hold (lane, true, 1.0f);
        for (int k = 0; k < 9; ++k) render (*e, in, sr, 512, 120, false);
        const auto a = render (*e, in, sr, 512, 120, false);
        e->hold (lane, false);
        const auto b = render (*e, in, sr, 512, 120, false);
        const size_t period = lane == Hang ? 512 : 6000, lat = (size_t) e->latencySamples();
        int wrong = 0;
        for (size_t i = 0; i + period < a.size(); ++i) wrong += a[i].l != a[i + period].l;
        for (size_t i = 5000; i < b.size(); ++i) wrong += b[i].l != in[i - lat].l;
        check (wrong == 0, std::string (laneName (lane)) + " held for 20 s still loops the same audio");
    }

    // ---- fuzz ----
    {
        Rng r;
        r.seed (99);
        float peak = 0;
        bool finite = true;
        for (int round = 0; round < 60; ++round)
        {
            const double rates[] { 44100, 48000, 88200, 96000, 192000, 22050 };
            const double rate = rates[r.range (6)];
            Params p;
            auto e = make (p, rate);
            for (int pat = 0; pat < kNumPatterns; ++pat)
                for (int l = 0; l < kNumLanes; ++l)
                    for (int s = 0; s < kMaxSteps; ++s)
                        if (r.next() < 0.4f) e->patterns.set (pat, l, s, (uint8_t) (1 + r.range (100)) | (r.next() < 0.5f ? PatternBank::kTie : 0));
            const auto in = r.next() < 0.5f ? noise ((size_t) (rate * 0.5), 1.0f) : sine ((size_t) (rate * 0.5), 60 + 3000 * r.next(), rate, 1.0f);
            double bpm = 20 + 380 * r.next();
            for (int k = 0; k < 4; ++k)
            {
                p.stepBeats = divBeats (r.range (kNumDivs));
                p.steps = 1 + r.range (32); p.swing = r.next(); p.pattern = r.range (8); p.chain = 1 + r.range (8);
                p.errors = r.next(); p.lock = r.range (9); p.seed = r.range (1000);
                p.radius = 25 + 33 * r.next(); p.revBeats = r.next() < 0.5f ? 0.0 : divBeats (r.range (kNumDivs)); p.click = 20 * r.next() * r.range (2);
                p.shufSlice = divBeats (r.range (kNumDivs)); p.shufRange = 8 * r.next(); p.shufReverse = r.next(); p.shufOctave = r.next();
                p.sigMode = (SignalMode) r.range (6); p.sigRate = r.next() < 0.5f ? 0.0 : divBeats (r.range (kNumDivs)); p.sigPitch = 20 + 18000 * r.next(); p.sigLength = 1000 * r.next(); p.sigLevel = r.next();
                p.repSize = divBeats (r.range (kNumDivs)); p.repAccel = r.bipolar(); p.repPitch = 12 * r.bipolar(); p.repDecay = r.next();
                p.spinMode = (SpinMode) r.range (5); p.spinTime = 4 * r.next(); p.spinWobble = r.next();
                p.skipTracks = 1 + r.range (8); p.skipDrift = r.next(); p.skipSeek = 60 * r.next();
                p.hangBuffer = 64 << r.range (7); p.hangScan = r.next(); p.hangCrackle = r.next(); p.hangSpread = 100 * r.next();
                p.conceal = (Conceal) r.range (4); p.scrDamage = 40 * r.next(); p.scrHits = 1 + r.range (16); p.scrDirt = r.next();
                p.codKbps = 8 + 248 * r.next(); p.codFrame = 64 << r.range (4); p.codLoss = r.next(); p.codGarble = r.next();
                p.dataMode = (DataMode) r.range (6); p.dataBits = 1 + 15 * r.next(); p.dataRate = 300 + 44000 * r.next(); p.dataErrors = r.next();
                p.genAmount = r.next(); p.genBeats = 0.5 * (1 << r.range (5));
                p.errorsOnly = r.next() < 0.3f; p.lowCut = 20 + 2000 * r.next(); p.highCut = 300 + 19700 * r.next(); p.width = 2 * r.next(); p.mix = r.next(); p.outGain = 2 * r.next();
                e->setParams (p);
                for (auto f : render (*e, in, rate, 1 + r.range (900), bpm, r.next() < 0.7f))
                {
                    if (! std::isfinite (f.l) || ! std::isfinite (f.r)) finite = false;
                    peak = std::max ({ peak, std::abs (f.l), std::abs (f.r) });
                }
            }
        }
        check (finite && peak <= 1.4101f, "fuzz: 240 random settings, peak " + num (peak));
    }

    // ---- feedback at 100% stays bounded and alive ----
    {
        Params p;
        p.genAmount = 1.0f; p.genBeats = 1.0; p.errors = 0.6f;
        auto e = make (p, sr);
        auto in = sine ((size_t) sr * 20, 220, sr, 0.4f);
        for (size_t i = (size_t) sr * 2; i < in.size(); ++i) in[i] = {};
        const auto out = render (*e, in, sr, 512);
        double tail = 0, top = 0;
        for (size_t i = in.size() - (size_t) sr * 2; i < in.size(); ++i) { tail += out[i].l * out[i].l; top = std::max (top, (double) std::abs (out[i].l)); }
        tail = std::sqrt (tail / (sr * 2));
        check (tail > 0.003 && top < 1.41, "GENERATIONS 100%: 18 s after the input stops the loop is at " + num (20 * std::log10 (tail), 1) + " dB");
    }

    // ---- CPU ----
    for (int k = 0; k < 2; ++k)
    {
        Params p;
        p.errors = k == 0 ? 0.0f : 1.0f;
        p.genAmount = k == 0 ? 0.0f : 0.5f;
        auto e = make (p, sr);
        if (k == 1) for (int l = 0; l < kNumLanes; ++l) e->patterns.setLane (0, l, "9---9---9---9---");
        const auto in = noise ((size_t) sr * 20);
        const auto t0 = std::chrono::steady_clock::now();
        render (*e, in, sr, 256);
        const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        check (s < 4.0, std::string (k == 0 ? "idle" : "all 9 lanes at once") + ": " + num (100 * s / 20.0) + "% of one core");
    }

    std::printf ("\n%d failure(s)\n", failures);
    return failures;
}
