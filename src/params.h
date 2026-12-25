#pragma once
#include "common.h"

namespace err
{
// The lanes, in signal order: each one processes what the previous one made.
enum Lane { Signal, Shuffle, Repeat, Spin, Skip, Hang, Scratch, Codec, Data, kNumLanes };
const char* laneName (int lane);

constexpr int kMaxSteps = 32;
constexpr int kNumPatterns = 8;

// note lengths in beats (quarter notes)
constexpr int kNumDivs = 12;
double divBeats (int i);
const char* divName (int i);   // 1 bar, 1/2, 1/4, 1/4T, 1/8, 1/8T, 1/16, 1/16T, 1/32, 1/32T, 1/64, 1/128

enum class SignalMode { Click, Sine, Noise, Pulse, Stream, Mixed };
enum class SpinMode { Stop, Start, Back, Half, Wobble };
enum class Conceal { Interpolate, Hold, Mute, Raw };
enum class DataMode { Crush, Flip, Overflow, Swap, MuLaw, Xor };

struct Params
{
    // sequence
    double stepBeats = 0.25;
    int steps = 16;
    float swing = 0.0f;      // 0..1
    int pattern = 0;
    int chain = 1;           // number of patterns played in a row, from `pattern`
    float errors = 0.0f;     // 0..1 random errors on empty steps
    int lock = 0;            // 0 = always new, else the randomness repeats every N patterns
    int seed = 1;

    bool on[kNumLanes] { true, true, true, true, true, true, true, true, true };
    float chance[kNumLanes] { 1, 1, 1, 1, 1, 1, 1, 1, 1 };
    bool trig[kNumLanes] {}; // held by hand

    // disc
    float radius = 40.0f;    // mm, 25..58: sets the time of one turn
    double revBeats = 0.0;   // > 0: one turn is locked to this note length
    float click = 2.0f;      // ms of crossfade on every jump

    // signal
    SignalMode sigMode = SignalMode::Click;
    double sigRate = 0.0;    // beats between repeats inside one error, 0 = once
    float sigPitch = 8000.0f, sigLength = 20.0f, sigLevel = 0.35f;   // Hz, ms (1000 = until the end), gain
    // shuffle
    double shufSlice = 0.5, shufRange = 4.0;   // beats
    float shufReverse = 0.0f, shufOctave = 0.0f;
    // repeat
    double repSize = 0.25;   // beats
    float repAccel = 0.0f;   // -1..1
    float repPitch = 0.0f;   // semitones per repeat
    float repDecay = 0.0f;   // 0..1
    // spin
    SpinMode spinMode = SpinMode::Stop;
    double spinTime = 1.0;   // beats
    float spinWobble = 0.0f;
    // skip
    int skipTracks = 1;
    float skipDrift = 0.0f, skipSeek = 0.0f;   // seek in ms
    // hang
    int hangBuffer = 512;    // samples at 44.1/48 kHz
    float hangScan = 0.0f, hangCrackle = 0.0f, hangSpread = 0.0f;   // spread in cents
    // scratch
    Conceal conceal = Conceal::Interpolate;
    float scrDamage = 8.0f;  // mm
    int scrHits = 1;         // scratches per turn
    float scrDirt = 0.0f;
    // codec
    float codKbps = 48.0f;
    int codFrame = 512;
    float codLoss = 0.0f, codGarble = 0.0f;
    // data
    DataMode dataMode = DataMode::Crush;
    float dataBits = 8.0f, dataRate = 44100.0f, dataErrors = 0.0f;

    // generations
    float genAmount = 0.0f;
    double genBeats = 4.0;

    // output
    bool errorsOnly = false;
    float lowCut = 20.0f, highCut = 20000.0f;
    float width = 1.0f, mix = 1.0f, outGain = 1.0f;
};
} // namespace err
