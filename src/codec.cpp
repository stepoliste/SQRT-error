#include "codec.h"

namespace err
{
// ---- MDCT through a complex FFT of 2N points ---------------------------------------------

void Mdct::prepare (int n)
{
    N = n;
    const int M = 2 * N;
    window.resize ((size_t) M);
    re.assign ((size_t) M, 0.0f);
    im.assign ((size_t) M, 0.0f);
    cosT.resize ((size_t) N);
    sinT.resize ((size_t) N);
    preC.resize ((size_t) M);
    preS.resize ((size_t) M);
    postC.resize ((size_t) M);
    postS.resize ((size_t) M);
    rev.resize ((size_t) M);
    const double n0 = 0.5 + N / 2.0;
    for (int i = 0; i < M; ++i)
    {
        window[(size_t) i] = (float) std::sin (M_PI * (i + 0.5) / M);
        preC[(size_t) i] = (float) std::cos (M_PI * i / M);            // e^{-i pi n / 2N}
        preS[(size_t) i] = (float) -std::sin (M_PI * i / M);
        postC[(size_t) i] = (float) std::cos (M_PI * n0 * (i + 0.5) / N);
        postS[(size_t) i] = (float) -std::sin (M_PI * n0 * (i + 0.5) / N);
    }
    for (int i = 0; i < N; ++i)
    {
        cosT[(size_t) i] = (float) std::cos (2.0 * M_PI * i / M);
        sinT[(size_t) i] = (float) -std::sin (2.0 * M_PI * i / M);
    }
    int bits = 0;
    while ((1 << bits) < M) ++bits;
    for (int i = 0; i < M; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        rev[(size_t) i] = r;
    }
}

void Mdct::fft (bool inverse)
{
    const int M = 2 * N;
    for (int i = 0; i < M; ++i)
    {
        const int j = rev[(size_t) i];
        if (j > i) { std::swap (re[(size_t) i], re[(size_t) j]); std::swap (im[(size_t) i], im[(size_t) j]); }
    }
    for (int len = 2; len <= M; len <<= 1)
    {
        const int half = len / 2, stride = M / len;
        for (int s = 0; s < M; s += len)
            for (int k = 0; k < half; ++k)
            {
                const float wr = cosT[(size_t) (k * stride)], wi = inverse ? -sinT[(size_t) (k * stride)] : sinT[(size_t) (k * stride)];
                float &ar = re[(size_t) (s + k)], &ai = im[(size_t) (s + k)], &br = re[(size_t) (s + k + half)], &bi = im[(size_t) (s + k + half)];
                const float tr = br * wr - bi * wi, ti = br * wi + bi * wr;
                br = ar - tr; bi = ai - ti;
                ar += tr; ai += ti;
            }
    }
}

void Mdct::forward (const float* x, float* X)
{
    for (int i = 0; i < 2 * N; ++i)
    {
        const float v = x[i] * window[(size_t) i];
        re[(size_t) i] = v * preC[(size_t) i];
        im[(size_t) i] = v * preS[(size_t) i];
    }
    fft (false);
    for (int k = 0; k < N; ++k)
        X[k] = re[(size_t) k] * postC[(size_t) k] - im[(size_t) k] * postS[(size_t) k];
}

void Mdct::inverse (const float* X, float* y)
{
    // the adjoint of the forward transform
    for (int k = 0; k < N; ++k)
    {
        re[(size_t) k] = X[k] * postC[(size_t) k];
        im[(size_t) k] = -X[k] * postS[(size_t) k];
    }
    std::fill (re.begin() + N, re.end(), 0.0f);
    std::fill (im.begin() + N, im.end(), 0.0f);
    fft (true);
    const float scale = 2.0f / (float) N;
    for (int i = 0; i < 2 * N; ++i)
        y[i] = (re[(size_t) i] * preC[(size_t) i] + im[(size_t) i] * preS[(size_t) i]) * window[(size_t) i] * scale;
}

// ---- codec ---------------------------------------------------------------------------------

void CodecStage::prepare (double sampleRate, int oversampling)
{
    sr = sampleRate;
    os = oversampling;
    in.prepare (4 * latency());
    wetRing.prepare (4 * latency());
    for (int i = 0; i < 4; ++i) mdct[i].prepare ((64 << i) * os);
    const size_t big = (size_t) (512 * os);
    for (int ch = 0; ch < 2; ++ch)
    {
        spec[ch].assign (big, 0.0f);
        prev[ch].assign (big, 0.0f);
    }
    block.assign (2 * big, 0.0f);
    time.assign (2 * big, 0.0f);
    edges.reserve (32);
    edgesFor = 0;
    fill = 0;
    lossRun = 0;
    wet = 0.0f;
    lastId = -1;
}

void CodecStage::quantise (std::vector<float>& mid, std::vector<float>& side, double budget, double kbps)
{
    const int bands = (int) edges.size() - 1;
    const double binHz = sr * 0.5 / edgesFor;
    const double top = std::min (20000.0, 3300.0 * std::pow (std::max (1.0, kbps / 8.0), 0.62));   // the encoder's low-pass
    const double side0 = 3.0 * std::min (1.0, edgesFor / (512.0 * os));   // short frames share their scale factors
    double energy[2][32] {}, mask[2][32] {};
    std::vector<float>* s[2] { &mid, &side };
    double loudest = 0.0;
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int b = 0; b < bands; ++b)
        {
            double e = 0.0;
            for (int k = edges[(size_t) b]; k < edges[(size_t) b + 1]; ++k) e += (double) (*s[ch])[(size_t) k] * (*s[ch])[(size_t) k];
            energy[ch][b] = e / std::max (1, edges[(size_t) b + 1] - edges[(size_t) b]);
            loudest = std::max (loudest, energy[ch][b]);
        }
        // simultaneous masking: about 15 dB below the band, spreading up slowly and down fast
        double up = 0.0;
        for (int b = 0; b < bands; ++b) { up = std::max (energy[ch][b], up * 0.08); mask[ch][b] = up * 0.03; }
        double down = 0.0;
        for (int b = bands - 1; b >= 0; --b) { down = std::max (energy[ch][b], down * 0.003); mask[ch][b] = std::max (mask[ch][b], down * 0.03) + 1.0e-13; }
    }
    if (loudest < 1.0e-12) return;

    // raise the noise over the threshold until the frame fits in its bits
    auto cost = [&] (double raise)
    {
        double bits = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int b = 0; b < bands; ++b)
                if (edges[(size_t) b] * binHz < top)
                {
                    const double ratio = energy[ch][b] / (mask[ch][b] * raise);
                    if (ratio > 1.0) bits += (edges[(size_t) b + 1] - edges[(size_t) b]) * (0.5 * std::log2 (ratio) + 0.25) + side0;
                }
        return bits;
    };
    double lo = -20.0, hi = 60.0;   // log2
    for (int it = 0; it < 14; ++it)
    {
        const double m = 0.5 * (lo + hi);
        (cost (std::exp2 (m)) > budget ? lo : hi) = m;
    }
    const double raise = std::exp2 (hi);
    for (int ch = 0; ch < 2; ++ch)
        for (int b = 0; b < bands; ++b)
        {
            const double noise = mask[ch][b] * raise;
            const bool gone = edges[(size_t) b] * binHz >= top || energy[ch][b] <= noise;
            // a band that barely fits keeps only its peaks
            const float step = (float) std::min (std::sqrt (12.0 * noise), 1.6 * std::sqrt (energy[ch][b]) + 1.0e-9), inv = 1.0f / step;
            for (int k = edges[(size_t) b]; k < edges[(size_t) b + 1]; ++k)
            {
                float& v = (*s[ch])[(size_t) k];
                v = gone ? 0.0f : std::copysign (std::floor (std::abs (v) * inv + 0.4054f) * step, v);
            }
        }
}

// Bit errors inside a frame that is decoded anyway: the numbers are there, but in the wrong place.
void CodecStage::garble (float amount)
{
    const int n = edgesFor, bands = (int) edges.size() - 1;
    const int ops = 1 + rng.range (1 + (int) (amount * 4.0f));
    for (int o = 0; o < ops; ++o)
    {
        const int kind = rng.range (5), a = rng.range (bands), b = rng.range (bands);
        const int a0 = edges[(size_t) a], b0 = edges[(size_t) b];
        const int w = std::min (edges[(size_t) a + 1] - a0, edges[(size_t) b + 1] - b0);
        const int shift = 1 + rng.range (std::max (2, (int) (n * 0.12f * amount)));
        const float boost = (float) (2 << rng.range (2));
        const uint32_t signs = rng.bits();
        for (auto& s : spec)
        {
            switch (kind)
            {
                case 0:   // two bands swapped
                    for (int k = 0; k < w; ++k) std::swap (s[(size_t) (a0 + k)], s[(size_t) (b0 + k)]);
                    break;
                case 1:   // the whole frame read from the wrong offset, up
                    for (int k = n - 1; k >= 0; --k) s[(size_t) k] = k >= shift ? s[(size_t) (k - shift)] : 0.0f;
                    break;
                case 2:   // a wrong scale factor
                    for (int k = a0; k < edges[(size_t) a + 1]; ++k) s[(size_t) k] *= boost;
                    break;
                case 3:   // high bands left over from an old frame
                    for (int k = a0; k < n; ++k) s[(size_t) k] = prev[&s == &spec[0] ? 0 : 1][(size_t) k];
                    break;
                default:  // signs
                    for (int k = a0; k < n; ++k)
                        if ((signs >> (k & 31)) & 1u) s[(size_t) k] = -s[(size_t) k];
                    break;
            }
        }
    }
}

void CodecStage::frame (int size, const Gate& g, const Params& p)
{
    const int64_t end = in.newest() + 1;
    while (wetRing.newest() < in.newest()) wetRing.push ({});
    if (! g.on)
    {
        // nothing to break: the input goes through with the same overlap as a clean frame would
        Mdct* m = nullptr;
        for (auto& t : mdct) if (t.size() == size) m = &t;
        if (m == nullptr) return;
        lossRun = 0;
        lastId = -1;
        edgesFor = 0;
        const double w = M_PI / (2.0 * size);
        for (int i = 0; i < 2 * size; ++i)
        {
            const int64_t at = end - 2 * size + i;
            if (at < 0) continue;
            const float a = (float) std::sin (w * (i + 0.5));
            if (i < size) wetRing.ref (at) = wetRing.at (at) + in.at (at) * (a * a);
            else wetRing.ref (at) = in.at (at) * (a * a);
        }
        return;
    }

    Mdct* m = nullptr;
    for (auto& t : mdct) if (t.size() == size) m = &t;
    if (m == nullptr) return;
    if (g.id != lastId)
    {
        rng.seed (g.seed);
        lastId = g.id;
        lossRun = 0;
    }
    if (edgesFor != size)
    {
        // about one band per Bark
        edgesFor = size;
        edges.clear();
        edges.push_back (0);
        const double hz[] = { 100, 200, 300, 400, 510, 630, 770, 920, 1080, 1270, 1480, 1720, 2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000, 15500, 20000 };
        for (double f : hz)
        {
            const int k = std::min (size, (int) std::lround (f / (sr * 0.5) * size));
            if (k > edges.back()) edges.push_back (k);
        }
        if (edges.back() < size) edges.push_back (size);
        for (auto& s : prev) std::fill (s.begin(), s.end(), 0.0f);
    }

    // A weak error is a better codec: strength moves the bit rate from 256 kbps down to BITRATE.
    const double kbps = 256.0 * std::pow (std::max (0.01, p.codKbps / 256.0), (double) g.level);
    const float loss = p.codLoss * g.level;
    if (lossRun > 0) --lossRun;
    else if (rng.next() < loss * loss * 0.5f + loss * 0.1f) { lossRun = 1 + rng.range (1 + (int) (loss * 12.0f)); hold = 1.0f; }

    if (lossRun > 0)
    {
        // packet loss concealment: the last good frame again, a little quieter every time
        lostFrames.fetch_add (1, std::memory_order_relaxed);
        hold *= 0.96f;
        for (int ch = 0; ch < 2; ++ch)
            for (int k = 0; k < size; ++k) spec[ch][(size_t) k] = prev[ch][(size_t) k] * hold;
    }
    else
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < 2 * size; ++i)
            {
                const int64_t at = end - 2 * size + i;
                const Frame f = at >= 0 ? in.at (at) : Frame {};
                block[(size_t) i] = ch == 0 ? f.l + f.r : f.l - f.r;   // mid / side
            }
            m->forward (block.data(), spec[ch].data());
            for (int k = 0; k < size; ++k) spec[ch][(size_t) k] *= 0.5f;
        }
        quantise (spec[0], spec[1], kbps * 1000.0 * size / sr, kbps);
        if (rng.next() < p.codGarble * g.level) garble (p.codGarble * g.level);
        for (int ch = 0; ch < 2; ++ch) std::copy_n (spec[ch].begin(), size, prev[ch].begin());
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        m->inverse (spec[ch].data(), time.data());
        for (int i = 0; i < 2 * size; ++i)
        {
            const int64_t at = end - 2 * size + i;
            if (at < 0) continue;
            const float v = time[(size_t) i];
            const Frame add { v, ch == 0 ? v : -v };
            if (i < size || ch == 1) wetRing.ref (at) = wetRing.at (at) + add;
            else wetRing.ref (at) = add;
        }
    }
}

Frame CodecStage::output (const Gate& g, int fade)
{
    const int64_t o = in.newest() - latency();
    if (o < 0) return {};
    const float step = 1.0f / (float) (fade + 1), target = g.on ? 1.0f : 0.0f;
    wet = target > wet ? std::min (target, wet + step) : std::max (target, wet - step);
    const Frame dry = in.at (o);
    if (wet <= 0.0f) return dry;
    return dry * (1.0f - wet) + wetRing.at (o) * wet;
}
} // namespace err
