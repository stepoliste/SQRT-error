#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace err
{
struct Frame
{
    float l = 0.0f, r = 0.0f;
    Frame operator* (float g) const { return { l * g, r * g }; }
    Frame operator+ (Frame o) const { return { l + o.l, r + o.r }; }
    Frame operator- (Frame o) const { return { l - o.l, r - o.r }; }
};

inline float clampf (float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
inline double clampd (double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
inline int64_t floorDiv (int64_t a, int64_t b) { int64_t q = a / b; return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q; }
inline int64_t floorMod (int64_t a, int64_t b) { return a - floorDiv (a, b) * b; }

// stateless hash (splitmix64 finaliser): the same inputs always give the same "random" number
inline uint64_t mix64 (uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

struct Rng
{
    uint32_t s = 0x1234567u;
    void seed (uint32_t v) { s = v != 0 ? v : 0x9E3779B9u; }
    uint32_t bits() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float next() { return (float) (bits() >> 8) * (1.0f / 16777216.0f); }            // 0 <= x < 1
    float bipolar() { return next() * 2.0f - 1.0f; }
    int range (int n) { return n <= 1 ? 0 : (int) (next() * (float) n); }              // 0 .. n-1
};

// Stereo history. Positions are absolute sample counts, so a read head is just a double.
class Ring
{
public:
    void prepare (int64_t minSize)
    {
        int64_t n = 1024;
        while (n < minSize) n <<= 1;
        data.assign ((size_t) n, Frame {});
        mask = n - 1;
        count = 0;
        paused = false;
    }
    void push (Frame f) { data[(size_t) (count & mask)] = f; ++count; }
    // For errors that hold on to old audio: recording stops before it would be overwritten, and starts
    // again when the reader has caught up. Returns true if the frame was recorded.
    bool pushKeeping (Frame f, bool holding, double needed)
    {
        const double lag = (double) newest() - needed;
        if (! holding) paused = false;
        else if (lag > 0.85 * (double) size()) paused = true;
        else if (lag < 0.25 * (double) size()) paused = false;
        if (paused) return false;
        push (f);
        return true;
    }
    int64_t newest() const { return count - 1; }
    int64_t size() const { return mask + 1; }
    int64_t oldest() const { return count - mask + 8; }
    Frame at (int64_t i) const { return data[(size_t) (i & mask)]; }
    Frame& ref (int64_t i) { return data[(size_t) (i & mask)]; }

    // 4-point Hermite; exact on integer positions
    Frame read (double pos) const
    {
        const double fl = std::floor (pos);
        const int64_t i = (int64_t) fl;
        const float t = (float) (pos - fl);
        if (t < 1.0e-6f) return at (i);
        const Frame a = at (i - 1), b = at (i), c = at (i + 1), d = at (i + 2);
        return { hermite (a.l, b.l, c.l, d.l, t), hermite (a.r, b.r, c.r, d.r, t) };
    }

private:
    static float hermite (float a, float b, float c, float d, float t)
    {
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }
    std::vector<Frame> data;
    int64_t mask = 0, count = 0;
    bool paused = false;
};
} // namespace err
