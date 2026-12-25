#include "data_errors.h"

namespace err
{
float DataStage::convert (float x, int ch, const Params& p, float amount)
{
    const float loud = std::min (1.0f, env * 1.4f + 0.0001f);   // wrecked formats are full scale: follow the music instead
    switch (p.dataMode)
    {
        case DataMode::Crush:
            if (amount > 0.0f) x += rng.bipolar() * amount * std::exp2 (-p.dataBits) * 2.0f;   // dither, from none to too much
            break;
        case DataMode::Flip:
            if (rng.next() < amount * amount * 0.25f)
            {
                const float scale = 32767.0f / loud;
                const int v = (int) std::lround (clampf (x * scale, -32768.0f, 32767.0f)) ^ (1 << (8 + rng.range (7)));
                x = (float) (int16_t) v / scale;
            }
            break;
        case DataMode::Overflow:
        {
            // two's complement wraps around instead of clipping
            const float limit = loud * (1.0f - 0.92f * amount) + 1.0e-6f;
            const float t = x / (2.0f * limit) + 0.5f;
            x = (t - std::floor (t) - 0.5f) * 2.0f * loud * 0.7f;
            break;
        }
        case DataMode::Swap:
        {
            const int v = (int) std::lround (clampf (x * 32767.0f, -32768.0f, 32767.0f));
            const int s = (int16_t) (uint16_t) (((v & 0xff) << 8) | ((v >> 8) & 0xff));
            const float wrong = (float) s / 32768.0f * loud * 0.6f;
            x += (wrong - x) * (0.15f + 0.85f * amount);
            break;
        }
        case DataMode::MuLaw:
        {
            // 8-bit mu-law bytes played as linear ones
            const float y = std::copysign (std::log1p (255.0f * std::min (1.0f, std::abs (x))) / std::log (256.0f), x);
            const float wrong = std::round (y * 127.0f) / 127.0f * loud * 0.8f;
            x += (wrong - x) * (0.25f + 0.75f * amount);
            break;
        }
        case DataMode::Xor:
        {
            const float scale = 32767.0f / loud;
            const int v = (int) std::lround (clampf (x * scale, -32768.0f, 32767.0f));
            const int keep = 0xffff >> (int) (16 - std::lround (16.0f * amount));   // more bits of the past
            const int w = (int16_t) (uint16_t) ((v ^ (before[ch] & keep)) & 0xffff);
            before[ch] = v;
            x = (float) w / scale * (1.0f - 0.35f * amount);
            break;
        }
    }
    if (p.dataBits < 15.95f)
    {
        const float q = std::exp2 (p.dataBits - 1.0f);
        x = std::round (x * q) / q;
    }
    return x;
}

void DataStage::process (Frame* io, int n, const Gate& g, const Params& p, const Clock& c)
{
    const double inc = std::min (1.0, p.dataRate / c.sampleRate);
    const bool everySample = p.dataRate >= 44000.0f;
    const float step = 1.0f / (float) (c.fade + 1);
    const float attack = (float) (1.0 - std::exp (-1.0 / (0.002 * c.sampleRate))), release = (float) (1.0 - std::exp (-1.0 / (0.12 * c.sampleRate)));
    if (g.on)
    {
        level = g.level;
        if (! wasOn || g.id != lastId) { rng.seed (g.seed); lastId = g.id; }
    }
    wasOn = g.on;
    const float target = g.on ? level : 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const Frame x = io[i];
        const float peak = std::max (std::abs (x.l), std::abs (x.r));
        env += (peak - env) * (peak > env ? attack : release);
        wet = target > wet ? std::min (target, wet + step) : std::max (target, wet - step);
        if (wet <= 0.0f) { phase = 1.0; continue; }
        phase += inc;
        if (phase >= 1.0 || everySample)
        {
            phase -= std::floor (phase);
            held = { convert (x.l, 0, p, p.dataErrors), convert (x.r, 1, p, p.dataErrors) };
        }
        io[i] = x * (1.0f - wet) + held * wet;
    }
}
} // namespace err
