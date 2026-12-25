#include "cd_errors.h"

namespace err
{
double scratchAngle (int hit, int hits, int seed)
{
    if (hit == 0) return 0.0;
    return (hit + 0.35 * ((double) (mix64 ((uint64_t) (hit + 77 * seed)) >> 48) / 65536.0 - 0.5)) / hits;
}

void CircMap::reset()
{
    std::fill (std::begin (bad), std::end (bad), false);
    std::fill (std::begin (oddHistory), std::end (oddHistory), 0u);
    frame = 0;
    lost = 0;
}

void CircMap::push (bool broken, uint8_t outL[6], uint8_t outR[6])
{
    bad[frame & (kHistory - 1)] = broken;
    // symbol i of the word that ends now was written 4*(27-i) frames ago
    uint32_t erased = 0;
    int count = 0;
    for (int i = 0; i < kSymbols; ++i)
        if (bad[(frame - (int64_t) kDelay * (kSymbols - 1 - i)) & (kHistory - 1)])
        {
            erased |= 1u << i;
            ++count;
        }
    if (count <= 4) { erased = 0; count = 0; }   // C2: distance 5, four erasures can be repaired
    lost = count;

    // word layout: 0-11 = L0 L2 L4 R0 R2 R4, 12-15 = Q parity, 16-27 = L1 L3 L5 R1 R3 R5 (high byte
    // first); the even samples were sent two frames later than the odd ones
    const uint32_t odd = oddHistory[(frame + 1) % 3];   // of two frames ago
    oddHistory[frame % 3] = erased >> 16;
    auto pair = [] (uint32_t bits, int word) { return (uint8_t) (((bits >> (2 * word)) & 1u) << 1 | ((bits >> (2 * word + 1)) & 1u)); };
    for (int k = 0; k < 3; ++k)
    {
        outL[2 * k] = pair (erased, k);
        outR[2 * k] = pair (erased, 3 + k);
        outL[2 * k + 1] = pair (odd, k);
        outR[2 * k + 1] = pair (odd, 3 + k);
    }
    ++frame;
}

void ScratchStage::prepare (double sampleRate, int oversampling)
{
    os = oversampling;
    ring.prepare ((int64_t) (sampleRate * 0.1) + 4 * kLookahead * os);
    flagMask = ring.size() - 1;
    for (auto& f : flags) f.assign ((size_t) ring.size(), 0);
    circ.reset();
    inFrame = 0;
    burst = 0;
    quiet = 1 << 20;
    wasOn = false;
    for (int ch = 0; ch < 2; ++ch) { good[ch] = held[ch] = 0.0f; run[ch] = 0; nextGood[ch] = -1; }
    env = 0.0f;
}

float ScratchStage::conceal (int ch, int64_t i, Conceal mode)
{
    const uint8_t f = flag (ch, i);
    const float x = sample (ch, i);
    if (f == 0)
    {
        good[ch] = x;
        run[ch] = 0;
        return x;
    }
    ++run[ch];
    const float away = clampf (1.0f - (float) (run[ch] - 24 * os) / (float) (24 * os), 0.0f, 1.0f);   // long losses are muted
    switch (mode)
    {
        case Conceal::Interpolate:
        {
            if (nextGood[ch] < i)
            {
                int64_t j = i + 1;
                const int64_t limit = i + 48 * os;
                while (j < limit && flag (ch, j) != 0) ++j;
                nextGood[ch] = j;
                if (run[ch] == 1) held[ch] = good[ch];
            }
            const float target = flag (ch, nextGood[ch]) == 0 ? sample (ch, nextGood[ch]) : 0.0f;
            held[ch] += (target - held[ch]) / (float) (nextGood[ch] - i + 1);
            return held[ch];
        }
        case Conceal::Hold: return good[ch] * away;
        case Conceal::Mute: return 0.0f;
        case Conceal::Raw:
        {
            // no concealment: the wrong bytes go to the DAC. Garbage follows the level of the music.
            const float size = std::min (0.7f, 2.5f * env + 0.002f);
            return clampf (x + ((f & 2) != 0 ? size : size / 64.0f) * rng.bipolar(), -1.0f, 1.0f);
        }
    }
    return x;
}

void ScratchStage::process (Frame* io, int n, const Gate& g, const Params& p, const Clock& c)
{
    const double rev = c.revSamples;
    for (int i = 0; i < n; ++i)
    {
        ring.push (io[i]);
        if (g.on && (! wasOn || g.id != lastId))
        {
            rng.seed (g.seed);
            angle = 0.0;
            nextHit = 0;
            lastId = g.id;
        }
        wasOn = g.on;

        if (++inFrame >= 6 * os)
        {
            inFrame = 0;
            if (g.on)
            {
                // scratches at fixed, uneven angles: they come back at every turn
                const double at = scratchAngle (nextHit, p.scrHits, p.seed);
                if (nextHit < p.scrHits && angle >= at)
                {
                    // 0.163 mm of track per frame (1.2 m/s, 7350 frames a second)
                    burst = std::max (burst, (int) std::lround (p.scrDamage * g.level / 0.1633));
                    ++nextHit;
                }
                angle += 6.0 * os / rev;
                if (angle >= 1.0) { angle -= 1.0; nextHit = 0; }
                const float dirt = p.scrDirt * g.level;
                if (rng.next() < dirt * dirt * 0.03f) burst = std::max (burst, 12 + rng.range (8 + (int) (dirt * 70.0f)));
            }
            const bool broken = burst > 0;
            if (burst > 0) --burst;
            uint8_t fl[6], fr[6];
            circ.push (broken, fl, fr);
            const int64_t base = ring.newest() - 6 * os + 1;
            uint32_t lost = 0;
            for (int k = 0; k < 6 * os; ++k)
            {
                flags[0][(size_t) ((base + k) & flagMask)] = fl[k / os];
                flags[1][(size_t) ((base + k) & flagMask)] = fr[k / os];
                lost += (fl[k / os] != 0 ? 1u : 0u) + (fr[k / os] != 0 ? 1u : 0u);
            }
            if (lost > 0)
            {
                lostSamples.fetch_add (lost / (uint32_t) os, std::memory_order_relaxed);
                quiet = 0;
            }
        }
        const int64_t o = ring.newest() - latency();
        if (quiet > latency() + 12 * os)
        {
            io[i] = o >= 0 ? ring.at (o) : Frame {};
            good[0] = io[i].l;
            good[1] = io[i].r;
            run[0] = run[1] = 0;
        }
        else
        {
            ++quiet;
            io[i] = o >= 0 ? Frame { conceal (0, o, p.conceal), conceal (1, o, p.conceal) } : Frame {};
        }
        env += (std::max (std::abs (good[0]), std::abs (good[1])) - env) * 0.001f;
    }
}
} // namespace err
