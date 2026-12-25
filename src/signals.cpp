#include "signals.h"

namespace err
{
void SignalStage::fire (const Gate& g, const Params& p, const Clock& c, bool first)
{
    const float pick = rng.next(), side = rng.next(), where = rng.next();
    mode = p.sigMode;
    // the height of the cell is the pitch: four octaves in semitones
    freq = p.sigPitch * std::exp2 (-std::round ((1.0 - g.level) * 48.0) / 12.0);
    gain = p.sigLevel;
    double ms = p.sigLength;
    if (mode == SignalMode::Mixed)
    {
        if (pick < 0.35f) mode = SignalMode::Click;
        else if (pick < 0.55f) { mode = SignalMode::Sine; freq = 7000.0 + 6000.0 * where; }
        else if (pick < 0.65f) { mode = SignalMode::Sine; freq = 45.0 + 20.0 * where; ms = std::max (ms, 60.0); }
        else if (pick < 0.85f) { mode = SignalMode::Noise; freq = 20000.0; }
        else mode = SignalMode::Stream;
    }
    if (mode == SignalMode::Click) { gain *= g.level; ms = 0.0; }
    freq = std::min (freq, c.sampleRate * 0.45);
    if (mode == SignalMode::Sine && freq > 5000.0) gain *= 0.5f;   // piercing enough at half level

    length = ms >= 999.0 ? INT64_MAX : std::max<int64_t> (c.os, (int64_t) (ms * 0.001 * c.sampleRate));
    left = length;
    played = 0;
    // the first sound of an error is in the middle, its repeats jump between the speakers
    panL = first || side < 0.65f ? 1.0f : 0.0f;
    panR = first || side >= 0.35f ? 1.0f : 0.0f;
    phase[0] = phase[1] = 0.0;
    bitsLeft = 0;
    words = 0;
    wordSeed = rng.bits();
}

// The bits of the input, one after the other. Every word is read four times, so the data has a pitch;
// with no input the words are made up.
float SignalStage::bit (Frame input)
{
    if (bitsLeft == 0)
    {
        if ((words & 3u) == 0)
        {
            const int v = (int) (clampf (0.5f * (input.l + input.r), -1.0f, 1.0f) * 32767.0f);
            word = std::abs (v) > 16 ? (uint32_t) (v & 0xffff) : (uint32_t) (mix64 (((uint64_t) wordSeed << 20) + words) & 0xffff);
        }
        ++words;
        bitsLeft = 16;
    }
    --bitsLeft;
    return ((word >> bitsLeft) & 1u) != 0 ? 0.6f : -0.6f;
}

void SignalStage::process (Frame* io, int n, const Gate& g, const Params& p, const Clock& c)
{
    const float step = 1.0f / (float) (c.fade + 1);
    for (int i = 0; i < n; ++i)
    {
        if (g.on)
        {
            const int64_t now = p.sigRate > 0.0 ? (int64_t) std::floor ((c.beat + i / c.samplesPerBeat) / p.sigRate + 1.0e-6) : 0;
            if (! wasOn || g.id != lastId)
            {
                rng.seed (g.seed);
                fire (g, p, c, true);
                lastId = g.id;
                slot = now;
            }
            else if (now != slot)
            {
                fire (g, p, c, false);
                slot = now;
            }
        }
        else left = 0;
        wasOn = g.on;

        // clicks are never faded, everything else follows CLICK (up to a quarter of its length)
        const float target = left > 0 ? 1.0f : 0.0f;
        const float s = mode == SignalMode::Click ? 1.0f : std::max (step, std::min (1.0f, 4.0f / (float) std::max<int64_t> (1, std::min<int64_t> (length, 1 << 24))));
        on = target > on ? std::min (target, on + s) : std::max (target, on - s);
        const float input = g.on && p.errorsOnly ? 0.0f : 1.0f;   // LISTEN Errors: silence between the sounds
        if (on <= 0.0f)
        {
            io[i] = io[i] * input;
            continue;
        }

        float l = 0.0f, r = 0.0f;
        const double inc = freq / c.sampleRate;
        switch (mode)
        {
            case SignalMode::Click:
                l = r = 1.0f;
                break;
            case SignalMode::Sine:
                // held tones beat slowly between left and right
                l = (float) std::sin (2.0 * M_PI * phase[0]);
                r = (float) std::sin (2.0 * M_PI * phase[1]);
                phase[0] += inc;
                phase[1] += inc + (length > (int64_t) (c.sampleRate * 0.5) ? 0.4 / c.sampleRate : 0.0);
                break;
            case SignalMode::Pulse:
                l = r = phase[0] < inc * c.os || played == 0 ? 1.0f : 0.0f;
                phase[0] += inc;
                break;
            default:
            {
                // new values at twice the pitch
                phase[0] += std::min (1.0, 2.0 * inc);
                if (played == 0 || phase[0] >= 1.0)
                {
                    phase[0] -= std::floor (phase[0]);
                    if (mode == SignalMode::Noise) { sampled[0] = rng.bipolar(); sampled[1] = rng.bipolar(); }
                    else sampled[0] = sampled[1] = bit (io[i]);
                }
                l = sampled[0];
                r = sampled[1];
                break;
            }
        }
        for (double& ph : phase) ph -= std::floor (ph);
        ++played;
        if (left > 0 && left != INT64_MAX) --left;
        io[i] = io[i] * ((1.0f - on) * input) + Frame { l * panL, r * panR } * (gain * on);
    }
}
} // namespace err
