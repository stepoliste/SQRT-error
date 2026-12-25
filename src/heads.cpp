#include "heads.h"

namespace err
{
// ---- HeadStage -------------------------------------------------------------------------

void HeadStage::prepare (double sampleRate, double seconds)
{
    ring.prepare ((int64_t) (sampleRate * seconds) + 64);
    cur = old = {};
    live = true;
    wasOn = residual = false;
    fadePos = fadeLen = 0;
    last = res = {};
    age = 0;
}

void HeadStage::jump (double pos, double speed, float gain, int fade)
{
    // a jump in the middle of a crossfade keeps the output continuous with a decaying offset
    residual = fadePos < fadeLen && fade > 0;
    old = cur;
    cur = { clampd (pos, (double) ring.oldest(), now()), speed, gain };
    fadeLen = fade;
    fadePos = 0;
}

Frame HeadStage::readHead (Head& h)
{
    const double newest = now(), oldest = (double) ring.oldest();
    // interpolation needs two samples of future, except on an exact sample
    if (h.speed != 1.0 || h.pos != std::floor (h.pos)) h.pos = std::min (h.pos, newest - 2.0);
    h.pos = clampd (h.pos, oldest, newest);
    const Frame f = ring.read (h.pos) * h.gain;
    h.pos += h.speed;
    return f;
}

void HeadStage::process (Frame* io, int n, const Gate& g, const Params& p, const Clock& c)
{
    for (int i = 0; i < n; ++i)
    {
        ring.pushKeeping (io[i], wasOn, wasOn ? needed() : 0.0);
        if (g.on && (! wasOn || g.id != lastId))
        {
            if (live) cur = { now(), 1.0, 1.0f };
            live = false;
            wasOn = true;
            lastId = g.id;
            age = 0;
            rng.seed (g.seed);
            start (g, p, c);
        }
        else if (! g.on && wasOn)
        {
            wasOn = false;
            jump (now(), 1.0, 1.0f, c.fade);
            live = true;
        }

        if (wasOn)
        {
            tick (g, p, c, i);
            ++age;
        }
        else if (fadePos >= fadeLen)
        {
            last = io[i];
            continue;
        }
        else if (live) cur.pos = now();

        Frame out = live ? io[i] : readHead (cur);
        if (fadePos < fadeLen)
        {
            const float t = (float) (fadePos + 1) / (float) (fadeLen + 1);
            const float a = t * t * (3.0f - 2.0f * t);
            out = readHead (old) * (1.0f - a) + out * a;
            if (residual)
            {
                if (fadePos == 0) res = last - out;
                out = out + res * (1.0f - a);
            }
            ++fadePos;
        }
        last = io[i] = out;
    }
}

// ---- Shuffle: slices of the last beats in the wrong order --------------------------------

void ShuffleStage::start (const Gate&, const Params&, const Clock&) { slice = INT64_MIN; }

void ShuffleStage::tick (const Gate& g, const Params& p, const Clock& c, int offset)
{
    const double beat = c.beat + offset / c.samplesPerBeat;
    const int64_t s = (int64_t) std::floor (beat / p.shufSlice + 1.0e-6);
    if (s == slice) return;
    slice = s;
    const double len = p.shufSlice * c.samplesPerBeat;
    const int fade = std::min (c.fade, (int) (len / 3));
    const float dice = rng.next(), where = rng.next(), rev = rng.next(), oct = rng.next(), dir = rng.next();
    if (dice >= g.level) { jump (now(), 1.0, 1.0f, fade); return; }
    const int count = std::max (1, (int) std::lround (p.shufRange / p.shufSlice));
    const double from = std::floor (now() - len * (1 + (int) (where * count)));
    double speed = 1.0;
    if (oct < p.shufOctave) speed = dir < 0.6f ? 0.5 : 2.0;
    if (rev < p.shufReverse) jump (from + len - 3.0, -speed, 1.0f, fade);
    else jump (from, speed, 1.0f, fade);
}

// ---- Repeat: the buffer that starts again ------------------------------------------------

void RepeatStage::start (const Gate& g, const Params& p, const Clock& c)
{
    // the first pass is the live sound; the height of the cell halves the size, down to 1/8
    const int halvings = std::clamp ((int) std::lround ((1.0f - g.level) * 4.0f), 0, 3);
    origin = now();
    len = std::max (32.0, p.repSize * c.samplesPerBeat / (double) (1 << halvings));
    left = len;
    semis = 0.0;
    gain = 1.0f;
    jump (origin, 1.0, 1.0f, c.fade);
}

void RepeatStage::tick (const Gate&, const Params& p, const Clock& c, int)
{
    if (left >= 1.0) { left -= 1.0; return; }
    len = clampd (len * std::pow (2.0, -(double) p.repAccel), 24.0 * c.os, 4.0 * c.samplesPerBeat);
    left += len - 1.0;
    semis = clampd (semis + p.repPitch, -48.0, 36.0);
    gain *= 1.0f - 0.9f * p.repDecay;
    const double speed = std::pow (2.0, semis / 12.0);
    jump (origin, speed, gain, std::min (c.fade, (int) (len / 3)));
}

// ---- Spin: the motor ---------------------------------------------------------------------

void SpinStage::start (const Gate&, const Params& p, const Clock& c)
{
    phase = 0.0;
    jump (now(), p.spinMode == SpinMode::Back ? -1.0 : 1.0, 1.0f, c.fade);
}

void SpinStage::tick (const Gate& g, const Params& p, const Clock& c, int)
{
    const double t = clampd ((double) age / std::max (1.0, p.spinTime * c.samplesPerBeat), 0.0, 1.0);
    double v = 1.0;
    switch (p.spinMode)
    {
        case SpinMode::Stop:  v = 1.0 - g.level * std::pow (t, 0.7); break;
        case SpinMode::Start: v = 1.0 - g.level * (1.0 - t) * (1.0 - t); break;
        case SpinMode::Back:  v = 1.0 - (1.0 + g.level) * std::min (1.0, t * 4.0); break;
        case SpinMode::Half:  v = 1.0 - 0.5 * g.level * std::min (1.0, t * 4.0); break;
        case SpinMode::Wobble: break;
    }
    // a disc with the hole off centre: slower and faster once a turn. Starting on the slow side
    // keeps the head behind the live sound.
    float w = p.spinWobble;
    if (p.spinMode == SpinMode::Wobble) w = std::max (0.25f, w) * g.level;
    phase += 2.0 * M_PI / c.revSamples;
    if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
    v *= 1.0 - 0.12 * w * w * std::sin (phase) - 0.02 * w * std::sin (phase);
    // rewound to the beginning of the memory: start again from the newest sound
    if (v < 0.0 && cur.pos <= (double) ring.oldest() + 8.0) jump (now(), v, 1.0f, c.fade);
    cur.speed = v == 1.0 ? 0.9999999 : v;
    cur.gain = p.spinMode == SpinMode::Back ? 1.0f : (float) clampd (std::abs (v) * 12.0, 0.0, 1.0);
}

// ---- Skip: the laser falls back one or more turns ------------------------------------------

void SkipStage::start (const Gate& g, const Params& p, const Clock& c)
{
    scratchAt = now();
    seekLen = (int) (p.skipSeek * 0.001 * c.sampleRate);
    hit (g, p, c);
}

// The laser is at the scratch. Usually it lands `tracks` turns back and comes to the same scratch
// again. A weak error sometimes lets it through, and the scratch is met again one turn later.
void SkipStage::hit (const Gate& g, const Params& p, const Clock& c)
{
    const double rev = std::floor (c.revSamples);
    landing = scratchAt - 4.0 * rev;
    const float through = rng.next(), drift = rng.next(), way = rng.next();
    if (age > 0 && through > g.level && scratchAt + rev <= now())
    {
        scratchAt += rev;           // no jump: the head just goes on
        left = (int64_t) rev;
        return;
    }
    int n = p.skipTracks;
    if (drift < p.skipDrift) n += (way < 0.5f ? -1 : 1) * (1 + rng.range (2));
    n = std::clamp (n, 1, 16);
    while (n > 1 && scratchAt - n * rev < (double) ring.oldest()) --n;
    left = (int64_t) (n * rev);
    landing = std::min (landing, scratchAt - n * rev);
    seek = seekLen;
    tracks.store (n, std::memory_order_relaxed);
    jump (scratchAt - n * rev, 1.0, 1.0f, std::min (c.fade, (int) (rev / 3)));
}

void SkipStage::tick (const Gate& g, const Params& p, const Clock& c, int)
{
    if (left-- <= 0) { hit (g, p, c); --left; }
    // silence while the servo looks for the track again
    if (seek > 0)
    {
        --seek;
        const int ramp = std::max (1, c.fade);
        cur.gain = seek >= ramp ? 0.0f : 1.0f - (float) seek / (float) ramp;
    }
}

// ---- Hang: the driver plays the same buffer again and again ----------------------------------

void HangStage::prepare (double sampleRate, double seconds)
{
    ring.prepare ((int64_t) (sampleRate * seconds) + 64);
    wasOn = false;
    wet = resGain = 0.0f;
    res = last = {};
}

float HangStage::run (Loop& lp, int ch, const Gate& g, const Params& p, const Clock& c)
{
    if (lp.t >= lp.len)
    {
        lp.t -= lp.len;
        lp.prevStart = lp.start;
        lp.prevLen = lp.len;
        lp.prevGain = lp.gain;
        lp.start = std::min (lp.start + p.hangScan * lp.len, (double) ring.newest() - lp.len - 4.0);
        // the height of the cell is the pitch: two octaves in semitones
        const double semis = std::round ((1.0 - g.level) * 24.0) + (ch == 0 ? -0.005 : 0.005) * p.hangSpread;
        lp.len = std::max (16.0, p.hangBuffer * c.os * std::pow (2.0, -semis / 12.0));
        lp.gain = 1.0f;
        if (p.hangCrackle > 0.0f)
        {
            const float d = rng.next();
            if (d < 0.35f * p.hangCrackle) lp.gain = 0.0f;                                                // underrun
            else if (d < 0.7f * p.hangCrackle) lp.start -= (1 + rng.range (6)) * std::floor (lp.len);    // an older buffer
        }
        lp.start = std::max (lp.start, (double) ring.oldest());
    }
    const double pos = lp.start + lp.t;
    const Frame f = ring.read (pos);
    float v = (ch == 0 ? f.l : f.r) * lp.gain;
    const double fade = std::min ((double) c.fade, lp.len * 0.25);
    if (lp.t < fade)
    {
        const Frame o = ring.read (lp.prevStart + lp.prevLen + lp.t);
        const float a = (float) (lp.t / fade);
        v = v * a + (ch == 0 ? o.l : o.r) * lp.prevGain * (1.0f - a);
    }
    lp.t += 1.0;
    return v;
}

void HangStage::process (Frame* io, int n, const Gate& g, const Params& p, const Clock& c)
{
    for (int i = 0; i < n; ++i)
    {
        ring.pushKeeping (io[i], wasOn, std::min (loop[0].start, loop[1].start));
        if (! g.on) wasOn = false;
        else held = g;
        if (g.on && (! wasOn || g.id != lastId))
        {
            rng.seed (g.seed);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& lp = loop[ch];
                const double semis = std::round ((1.0 - g.level) * 24.0) + (ch == 0 ? -0.005 : 0.005) * p.hangSpread;
                lp.len = lp.prevLen = std::max (16.0, p.hangBuffer * c.os * std::pow (2.0, -semis / 12.0));
                lp.start = std::max ((double) ring.oldest(), (double) ring.newest() - 2.0 * lp.len - c.fade - 4.0);
                lp.prevStart = lp.start;
                lp.gain = lp.prevGain = 1.0f;
                lp.t = c.fade;   // past the fade-in of the loop, the stage fades by itself
                if (lp.t >= lp.len) lp.t = 0.0;
            }
            // a retrigger while hanging changes buffer: keep the output continuous
            if (wasOn && c.fade > 0) { res = last; resGain = 1.0f; }
            wasOn = true;
            lastId = g.id;
        }
        const float target = wasOn ? 1.0f : 0.0f;
        const float step = 1.0f / (float) (c.fade + 1);
        wet = target > wet ? std::min (target, wet + step) : std::max (target, wet - step);
        if (wet > 0.0f)
        {
            Frame h { run (loop[0], 0, held, p, c), run (loop[1], 1, held, p, c) };
            if (resGain > 0.0f)
            {
                h = h * (1.0f - resGain) + res * resGain;
                resGain -= step;
            }
            last = h;
            io[i] = wet >= 1.0f ? h : io[i] * (1.0f - wet) + h * wet;
        }
        else resGain = 0.0f;
    }
}
} // namespace err
