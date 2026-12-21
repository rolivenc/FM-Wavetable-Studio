// FM Wavetable Studio - wavetable generation engine.
// Faithful port of the generator in Jesse Hufstetler's "Serum FM Wavetable Studio"
// (Glow Shrimp Software, 2015-2018), with two fixes:
//   * a frame whose output feeds are all zero renders silence instead of NaN
//   * an out-of-range waveshape renders silence (as the original did) but never crashes
// Pure C++ (no JUCE) so it can be unit tested on its own.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <thread>
#include <utility>
#include <vector>
#include "ShapesSK.h"
#include "BandLimit.h"

namespace fmws
{
constexpr int kFrameSize   = 2048;
constexpr int kNumFrames   = 256;
constexpr int kNumLegacyShapes = 36;                           // 0..35: the original app's shapes (35 was hidden in its menu)
constexpr int kNumShapes   = kNumLegacyShapes + sk::numShapes;  // 36+: Soundkiller shapes (ShapesSK.h)
constexpr int kNumPowers   = 5;    // 1, /10, /100, /1,000, /10,000
constexpr int kNumCurves   = 10;
constexpr int kMaxOscs     = 64;
constexpr double kFmIndex  = 300.0; // phase-mod depth used by the original
constexpr double kTwoPi    = 6.283185307179586476925286766559;
constexpr double kPi       = 3.1415926535897932384626433832795;

struct Osc
{
    uint8_t shape        = 0;    // 0..35
    uint8_t power        = 0;    // 0..4  -> divide by 10^power
    uint8_t harmonic     = 0;    // 0..255 -> harmonic number (value + 1)
    uint8_t fmStart      = 0;    // "Feed Next" start (0..255)
    uint8_t fmEnd        = 0;
    uint8_t fmCurve      = 0;    // 0..9
    uint8_t outStart     = 0;    // "Feed Out" start (0..255)
    uint8_t outEnd       = 0;
    uint8_t outCurve     = 0;
    bool    linkFm       = true; // "equal" checkboxes
    bool    linkOut      = true;
    bool    phaseInvert  = false;
    bool    mute         = false; // new: bypass without deleting

    // Original files stored shape+power in one byte: shape*5 + power (only the original 36 shapes fit)
    bool isLegacyShape() const { return shape < kNumLegacyShapes; }
    uint8_t legacyWaveshape() const { return (uint8_t) ((isLegacyShape() ? shape : 0) * 5 + power); }
    void setLegacyWaveshape (int b) { shape = (uint8_t) (b / 5); power = (uint8_t) (b % 5); }
};

using Recipe = std::vector<Osc>;

inline const char* shapeName (int s)
{
    static const char* names[kNumLegacyShapes] = {
        "Sine", "Triangle", "Square", "Saw", "Phat Sub", "Vintage Saw 1", "Vintage Saw 2",
        "Vintage Square", "Sin^2", "Sin^3", "Pulse 5", "Octaved Sine", "Octaved Square",
        "Octaved Saw", "Octaved Pulse", "Sin^(1/2)", "Sin^(1/3)", "LoFi Sin", "LoFi Saw",
        "Octaved Triangle", "Blip", "LoFi Blip", "LoFi Sin 2", "LoFi Sin 3", "LoFi Tri 1",
        "LoFi Tri 2", "LoFi Tri 3", "Tri^2", "Tri^3", "Tri^(1/2)", "Tri^(1/3)",
        "pos Tri^2", "pos Tri^3", "pos Tri^(1/2)", "pos Tri^(1/3)", "Curve Saw" };
    if (s >= kNumLegacyShapes && s < kNumShapes) return sk::name (s - kNumLegacyShapes);
    return (s >= 0 && s < kNumLegacyShapes) ? names[s] : "Unused";
}

// The order shapes appear in the menu and in prev/next. Original and Soundkiller shapes are mixed by
// family, starting the way Serum 2's basic shapes do (Saw, Sine, Triangle, Saw Square, Square, pulses).
struct ShapeGroup { const char* title; std::vector<const char*> names; };
inline const std::vector<ShapeGroup>& shapeLibrary()
{
    static const std::vector<ShapeGroup> lib = {
        { "Basic",            { "Saw", "Sine", "Triangle", "Saw Square", "Square", "Pulse 25", "Pulse 12", "Pulse 5", "Soft Square", "Trapezoid" } },
        { "Round & Sub",      { "Phat Sub", "Half Sine", "Rect Sine", "Shark Fin", "Exp Ramp", "Curve Saw" } },
        { "Vintage",          { "Vintage Saw 1", "Vintage Saw 2", "Vintage Square" } },
        { "Shaped Sine",      { "Sin^2", "Sin^3", "Sin^(1/2)", "Sin^(1/3)" } },
        { "Shaped Triangle",  { "Tri^2", "Tri^3", "Tri^(1/2)", "Tri^(1/3)", "pos Tri^2", "pos Tri^3", "pos Tri^(1/2)", "pos Tri^(1/3)" } },
        { "Octaves & Organ",  { "Octaved Sine", "Octaved Triangle", "Octaved Saw", "Octaved Square", "Octaved Pulse", "Organ" } },
        { "Fold & Sync",      { "Fold Soft", "Fold Hard", "Sync Sine 1.5", "Sync Saw 1.5", "Sync Saw 2.5" } },
        { "Vocal",            { "Vowel A", "Vowel E", "Vowel O", "Vowel U" } },
        { "LoFi",             { "LoFi Sin", "LoFi Sin 2", "LoFi Sin 3", "LoFi Saw", "LoFi Tri 1", "LoFi Tri 2", "LoFi Tri 3" } },
        { "Spikes & Noise",   { "Blip", "LoFi Blip", "Harm Noise" } } };
    return lib;
}

inline const char* powerName (int p)
{
    static const char* names[kNumPowers] = { "1", "/10", "/100", "/1k", "/10k" };
    return (p >= 0 && p < kNumPowers) ? names[p] : "?";
}

inline const char* curveName (int c)
{
    static const char* names[kNumCurves] = { "Linear", "Fast End 1", "Fast End 2", "Fast End 3",
        "Fast End 4", "Fast Start 1", "Fast Start 2", "Fast Start 3", "Fast Start 4", "Blip" };
    return (c >= 0 && c < kNumCurves) ? names[c] : "Linear";
}

// ---------------------------------------------------------------------------
// Waveshapes - identical math to oscFunction() in the original MainWindow.xaml.cs
// ---------------------------------------------------------------------------
inline double sanitize (double v) { return (v <= 1.0 && v >= -1.0) ? v : 0.0; }
inline double sgn (double v)      { return (v > 0) - (v < 0); }
inline double sq (double v)       { return v * v; }
inline double pow11 (double v)    { const double v2 = v * v, v4 = v2 * v2, v8 = v4 * v4; return v8 * v2 * v; }
inline double pow13 (double v)    { const double v2 = v * v, v4 = v2 * v2, v8 = v4 * v4; return v8 * v4 * v; }

// matches C#: x>=0 ? x % 2pi : 2pi + x % 2pi  (C# % keeps the dividend's sign, like fmod)
inline double wrapPhase (double x)
{
    if (x >= 0 && x < kTwoPi) return x; // most calls: no fmod needed
    return x >= 0 ? std::fmod (x, kTwoPi) : kTwoPi + std::fmod (x, kTwoPi);
}
// fmod (y, 2pi) for y in [0, 4pi): one subtraction, bit-identical (Sterbenz)
inline double wrapOnce (double y) { return y >= kTwoPi ? y - kTwoPi : y; }

inline double shapeRaw (int type, double x)
{
    static const double kHalfPow[4] = { std::pow (0.5, 1.0 / 2.0), std::pow (0.5, 1.0 / 3.0), 0.25, 0.125 }; // phase offsets of the "pos Tri" shapes
    x = wrapPhase (x);
    double r = 0;
    switch (type)
    {
        case 0:  r = std::sin (x); break;
        case 1:  x = wrapOnce (x + kPi / 2); r = (std::abs (x / kPi - 1) - .5) * -2; break;
        case 2:  r = x < kPi ? 1 : -1; break;
        case 3:  x = wrapOnce (x + kPi); r = x / kPi - 1; break;
        case 4:
        {   // sin(kx) from one sin/cos pair instead of four sin calls
            const double s = std::sin (x), c = std::cos (x), s2 = 2 * s * c, c2 = 1 - 2 * s * s;
            r = (s * .8366 + s2 * .0817 + (3 * s - 4 * s * s * s) * .05229 + 2 * s2 * c2 * .02941) * 1.26;
            break;
        }
        case 5:  x = wrapOnce (x + kPi); r = std::sin (.5 * x - kPi / 2); break;
        case 6:  x = wrapOnce (x + kPi); r = pow11 (x / kPi - 1); break;
        case 7:  r = x < kPi ? 1 : -1; r *= pow11 ((-(x < kPi ? x : x - kPi) / kPi / 2 + .5) * 2); break;
        case 8:  { const double s = std::sin (x); r = s * s * sgn (s); break; }
        case 9:  { const double s = std::sin (x); r = s * s * s; break; }
        case 10: r = x < kPi / 10 ? 1 : -1; break;
        case 11: { const double s = std::sin (x), c = std::cos (x), s2 = 2 * s * c, c2 = 1 - 2 * s * s; r = (s + s2 + 2 * s2 * c2) * .445; break; }
        case 12: r = (sgn (std::sin (x)) + sgn (std::sin (x * 2)) + sgn (std::sin (x * 4))) * (1.0 / 3); break;
        case 13:
            x = wrapOnce (x + kPi);
            r = (((std::floor (x / kPi / 2) - x / kPi / 2) + .5)
               + ((std::floor (x / kPi) - x / kPi) + .5)
               + ((std::floor (2 * x / kPi) - 2 * x / kPi) + .5)) * (2.0 / 3);
            break;
        case 14: r = (shapeRaw (10, x) + shapeRaw (10, x * 2) + shapeRaw (10, x * 4)) * (1.0 / 3); break;
        case 15: { double s = std::sin (x); r = sanitize (std::sqrt (std::abs (s)) * (s / std::abs (s))); break; }
        case 16: { double s = std::sin (x); r = sanitize (std::cbrt (std::abs (s)) * (s / std::abs (s))); break; }
        case 17: r = std::sin (std::floor (x * 8 / kPi) * kPi / 8.0); break;
        case 18: x = wrapOnce (x + kPi); r = (std::floor (x * 8 / kPi) * kPi / 8.0) / kPi - 1; break;
        case 19: r = (shapeRaw (1, x) + shapeRaw (1, x * 2) + shapeRaw (1, x * 4)) * (1.0 / 3); break;
        case 20: r = pow13 (std::sin (x / 2)); break;
        case 21: r = pow13 (std::sin ((std::floor (x * 8 / kPi) * kPi / 8.0) / 2)); break;
        case 22: r = std::sin (std::floor (x * 4 / kPi) * kPi / 4.0); break;
        case 23: r = std::sin (std::floor (x * 3 / kPi) * kPi / 3.0); break;
        case 24: x = wrapOnce (x + kPi / 2); r = (std::abs ((std::floor (x * 8 / kPi) * kPi / 8.0) / kPi - 1) - .5) * -2; break;
        case 25: x = wrapOnce (x + kPi / 2); r = (std::abs ((std::floor (x * 4 / kPi) * kPi / 4.0) / kPi - 1) - .5) * -2; break;
        case 26: x = wrapOnce (x + kPi / 2); r = (std::abs ((std::floor (x * 3 / kPi) * kPi / 3.0) / kPi - 1) - .5) * -2; break;
        case 27: r = sq (shapeRaw (1, x));                            if (x > kPi) r = -r; break;
        case 28: { const double a = std::abs (shapeRaw (1, x)); r = a * a * a; }      if (x > kPi) r = -r; break;
        case 29: r = std::sqrt (std::abs (shapeRaw (1, x)));          if (x > kPi) r = -r; break;
        case 30: r = std::cbrt (std::abs (shapeRaw (1, x)));        if (x > kPi) r = -r; break;
        case 31: x = std::fmod (x + kPi * kHalfPow[0] - kPi / 2, kTwoPi); r = (sq ((shapeRaw (1, x) + 1) / 2.0) - 0.5) * 2; break;
        case 32: { x = std::fmod (x + kPi * kHalfPow[1] - kPi / 2, kTwoPi); const double a = (shapeRaw (1, x) + 1) / 2.0; r = (a * a * a - 0.5) * 2; break; }
        case 33: x = std::fmod (x + kPi * kHalfPow[2] - kPi / 2, kTwoPi); r = (std::sqrt ((shapeRaw (1, x) + 1) / 2.0) - 0.5) * 2; break;
        case 34: x = std::fmod (x + kPi * kHalfPow[3] - kPi / 2, kTwoPi); r = (std::cbrt ((shapeRaw (1, x) + 1) / 2.0) - 0.5) * 2; break;
        case 35:
        {
            double a = x / kPi - 1, b = -sgn (a);
            r = sq (1 - std::sqrt (std::abs (a)));
            r = r * b - b;
            break;
        }
        default:
            r = (type >= kNumLegacyShapes && type < kNumShapes) ? sk::value (type - kNumLegacyShapes, x) : 0.0;
            break;
    }
    return r;
}

inline double oscValue (int shape, int power, double x, bool invert)
{
    static const double div[kNumPowers] = { 1.0, 10.0, 100.0, 1000.0, 10000.0 };
    double r = shapeRaw (shape, x) / div[(power >= 0 && power < kNumPowers) ? power : 0];
    if (! std::isfinite (r)) r = 0;
    return invert ? -r : r;
}

// One loop per shape, with the shape fixed at compile time so the switch is resolved outside the loop.
// fill (v, xs, h, prev, fmIn): v[s] = oscValue (shape, power, xs[s] * h + prev[s] * fmIn * kFmIndex, invert)
// len is kFrameSize, or kFrameSize * oversample when the table is being band-limited.
namespace detail
{
template <int Shape>
inline void fillShape (double* v, const double* xs, int len, double h, const double* prev, double in, double div, bool invert)
{
    for (int s = 0; s < len; ++s)
    {
        const double x = prev != nullptr ? xs[s] * h + prev[s] * in * kFmIndex : xs[s] * h;
        double r = shapeRaw (Shape, x) / div;
        if (! std::isfinite (r)) r = 0;
        v[s] = invert ? -r : r;
    }
}

using FillFn = void (*) (double*, const double*, int, double, const double*, double, double, bool);

template <int... S>
constexpr std::array<FillFn, sizeof... (S)> makeFillTable (std::integer_sequence<int, S...>) { return { &fillShape<S>... }; }

inline void fillOsc (const Osc& o, double* v, const double* xs, int len, const double* prev, double in)
{
    static constexpr auto table = makeFillTable (std::make_integer_sequence<int, kNumShapes>{});
    static const double div[kNumPowers] = { 1.0, 10.0, 100.0, 1000.0, 10000.0 };
    const double d = div[o.power < kNumPowers ? o.power : 0];
    const double h = o.harmonic + 1;
    if (o.shape < kNumShapes) table[o.shape] (v, xs, len, h, prev, in, d, o.phaseInvert);
    else for (int s = 0; s < len; ++s) v[s] = 0.0; // out-of-range shape renders silence
}
} // namespace detail

// Morph curves - identical to getFeed() in the original
inline double curveProgress (int curve, double p)
{
    auto superellipse = [] (double prog, double v)
    { return std::pow (std::abs (1 - std::pow (std::abs (prog - 1), v)), 1.0 / v); };
    switch (curve)
    {
        case 1: return superellipse (p, 1.0 / 1.5);
        case 2: return superellipse (p, 1.0 / 2.0);
        case 3: return superellipse (p, 1.0 / 2.5);
        case 4: return superellipse (p, 1.0 / 3.0);
        case 5: return superellipse (p, 1.5);
        case 6: return superellipse (p, 2.0);
        case 7: return superellipse (p, 2.5);
        case 8: return superellipse (p, 3.0);
        case 9: return std::pow (std::sin (p * kPi), 13.0);
        default: return p;
    }
}

inline double feedAt (int start, int end, int curve, int frame, int numFrames = kNumFrames)
{
    if (start == end) return start / 255.0; // a*(1-p) + a*p wobbles in the last bit; keep it exactly constant so frames can be reused
    double p = numFrames > 1 ? (double) frame / (double) (numFrames - 1) : 0.0;
    p = curveProgress (curve, p);
    return (start / 255.0) * (1 - p) + (end / 255.0) * p;
}

// ---------------------------------------------------------------------------
// Splits [0, numFrames) into contiguous blocks, one per thread, and runs body (from, to, stop) on each.
// stop() is polled once per frame. shouldAbort is only ever called on the calling thread.
// ---------------------------------------------------------------------------
inline int frameThreads (int numFrames)
{
    const int hw = (int) std::max (1u, std::thread::hardware_concurrency());
    return std::max (1, std::min (hw, numFrames / 16));
}

template <typename AbortFn, typename Body>
inline bool parallelFrames (int numFrames, int numThreads, AbortFn& shouldAbort, Body&& body)
{
    std::atomic<bool> aborted { false };
    auto pollCaller = [&] { if (! aborted && shouldAbort()) aborted = true; return aborted.load(); };
    auto pollWorker = [&] { return aborted.load (std::memory_order_relaxed); };

    if (numThreads <= 1) { body (0, numFrames, pollCaller); return ! aborted; }

    const int per = (numFrames + numThreads - 1) / numThreads;
    std::atomic<int> running { numThreads - 1 };
    std::vector<std::thread> workers;
    for (int t = 1; t < numThreads; ++t)
        workers.emplace_back ([&, t] { body (t * per, std::min (numFrames, (t + 1) * per), pollWorker); --running; });
    body (0, std::min (numFrames, per), pollCaller);
    while (running.load() > 0) { pollCaller(); std::this_thread::yield(); } // a newer edit still cancels quickly
    for (auto& w : workers) w.join();
    return ! aborted;
}

// ---------------------------------------------------------------------------
// Table renderer. out must hold numFrames * kFrameSize floats.
// shouldAbort is polled once per frame (on the calling thread only) so a newer edit can cancel a stale render.
//
// Same result as the original sample-by-sample loop, but:
//  * each oscillator is rendered as a whole 2048-sample buffer and kept between frames; it is only
//    recomputed when its own FM input changed (an oscillator with no FM input never changes at all),
//    so recipes that only morph output levels compute every oscillator once instead of 256 times
//  * oscillators that are silent this frame and feed nothing audible are skipped
//  * frames are split across CPU cores when the FM amounts morph
//
// Anti-aliasing (oversample > 1, a power of two):
// the original sampled each cycle straight at 2048 points, so FM sidebands and sharp edges above the
// frame's Nyquist folded back as inharmonic noise (its author's one regret about the app). Here each
// oscillator is evaluated at 2048 * oversample points (its FM input too, so the FM is computed at the
// high rate), then band-limited to harmonics 0..1023 once, when it is recomputed. Mixing is linear, so
// mixing the band-limited oscillators equals band-limiting the mix, and the per-frame cost is unchanged.
// oversample = 1 is the original app's output, sample for sample.
// ---------------------------------------------------------------------------
constexpr int kAntiAliasOff     = 1;
constexpr int kAntiAliasDefault = kAntiAliasOff; // new sessions start with the original app's output

namespace detail
{
struct FrameRenderer
{
    const std::vector<const Osc*>& oscs;
    const double* fm;    // [frame * N + i]
    const double* gain;  // [frame * N + i]
    const double* xs;    // phase of each sample, 0..2pi (len of them)
    float* out;
    const int len;       // samples per oscillator buffer: kFrameSize * oversample

    // per-oscillator cache: the buffer and the FM input it was rendered with
    std::vector<double> vals;      // n * len, at the (over)sampling rate: feeds the next oscillator
    std::vector<double> lo;        // n * kFrameSize band-limited copies, only when len > kFrameSize
    CycleDecimator decimator;
    std::vector<double> inFm;
    std::vector<uint32_t> version, inVersion;
    std::vector<char> valid, needed;
    int lastFrame = -1;

    FrameRenderer (const std::vector<const Osc*>& o, const double* f, const double* g, const double* x, float* dst,
                   int samplesPerOsc = kFrameSize)
        : oscs (o), fm (f), gain (g), xs (x), out (dst), len (samplesPerOsc),
          vals (o.size() * (size_t) samplesPerOsc), lo (samplesPerOsc > kFrameSize ? o.size() * kFrameSize : 0), inFm (o.size(), 0.0), version (o.size(), 0), inVersion (o.size(), 0),
          valid (o.size(), 0), needed (o.size(), 0) {}

    void render (int f)
    {
        const size_t n = oscs.size();
        const double* fmF = fm + (size_t) f * n;
        const double* gF  = gain + (size_t) f * n;
        float* frame = out + (size_t) f * kFrameSize;

        double total = 0;
        for (size_t i = 0; i < n; ++i) total += gF[i];
        if (total <= 0.0) { std::fill (frame, frame + kFrameSize, 0.0f); lastFrame = -1; return; } // fix: original divided by zero here

        // which oscillators matter this frame (audible, or feeding one that is)
        bool changed = false;
        for (size_t i = n; i-- > 0;)
            needed[i] = gF[i] != 0.0 || (i + 1 < n && needed[i + 1] && fmF[i] != 0.0);

        for (size_t i = 0; i < n; ++i)
        {
            if (! needed[i]) continue;
            const double in = i > 0 ? fmF[i - 1] : 0.0;
            const bool upstream = in != 0.0;
            if (valid[i] && inFm[i] == in && (! upstream || inVersion[i] == version[i - 1])) continue; // unchanged

            double* v = vals.data() + i * (size_t) len;
            if (upstream)
            {
                fillOsc (*oscs[i], v, xs, len, vals.data() + (i - 1) * (size_t) len, in);
                inVersion[i] = version[i - 1];
            }
            else
                fillOsc (*oscs[i], v, xs, len, nullptr, 0.0);
            if (len > kFrameSize)
                decimator.process (v, len, lo.data() + i * kFrameSize, kFrameSize);
            changed = true;
            inFm[i] = in; valid[i] = 1; ++version[i];
        }

        // nothing recomputed and the same levels as the frame before -> same frame
        if (! changed && lastFrame >= 0 && std::equal (gF, gF + n, gain + (size_t) lastFrame * n))
        {
            std::copy_n (out + (size_t) lastFrame * kFrameSize, kFrameSize, frame);
            lastFrame = f;
            return;
        }
        lastFrame = f;

        // mix in the original order so the sum is bit-identical
        double mix[kFrameSize] = {};
        for (size_t i = 0; i < n; ++i)
        {
            if (gF[i] == 0.0) continue;
            const double w = gF[i] / total;
            const double* v = len > kFrameSize ? lo.data() + i * kFrameSize : vals.data() + i * kFrameSize;
            for (int s = 0; s < kFrameSize; ++s) mix[s] += v[s] * w;
        }
        for (int s = 0; s < kFrameSize; ++s) frame[s] = (float) mix[s];
    }
};
} // namespace detail

template <typename AbortFn>
inline bool renderTable (const Recipe& recipe, float* out, AbortFn shouldAbort, int numFrames = kNumFrames,
                         int oversample = kAntiAliasOff)
{
    std::vector<const Osc*> oscs;
    for (auto& o : recipe) if (! o.mute) oscs.push_back (&o);
    const size_t n = oscs.size();

    // feeds for every frame up front (cheap) so frames can be rendered in any order
    std::vector<double> fm ((size_t) numFrames * n), gain ((size_t) numFrames * n);
    bool fmMorphs = false;
    for (size_t i = 0; i < n; ++i)
    {
        const Osc& o = *oscs[i];
        fmMorphs |= o.fmStart != o.fmEnd;
        for (int f = 0; f < numFrames; ++f)
        {
            fm[(size_t) f * n + i]   = feedAt (o.fmStart,  o.fmEnd,  o.fmCurve,  f, numFrames);
            gain[(size_t) f * n + i] = feedAt (o.outStart, o.outEnd, o.outCurve, f, numFrames);
        }
    }
    const int len = kFrameSize * std::max (1, oversample);
    std::vector<double> xs ((size_t) len);
    for (int s = 0; s < len; ++s) xs[(size_t) s] = (double) s / len * kTwoPi;

    // Static FM: every oscillator is computed once and the rest is mixing, so one thread is plenty.
    // Morphing FM: frames are independent, so they are split across cores.
    const int threads = fmMorphs && n > 0 ? frameThreads (numFrames) : 1;
    return parallelFrames (numFrames, threads, shouldAbort, [&] (int from, int to, auto&& stop)
    {
        detail::FrameRenderer fr (oscs, fm.data(), gain.data(), xs.data(), out, len);
        for (int f = from; f < to && ! stop(); ++f) fr.render (f);
    });
}

inline bool renderTable (const Recipe& r, float* out, int numFrames = kNumFrames, int oversample = kAntiAliasOff)
{
    return renderTable (r, out, [] { return false; }, numFrames, oversample);
}

// The recipe a new session / INIT opens with: one plain sine (the original app started on "Curve Saw")
inline Recipe defaultRecipe()
{
    Osc o;
    o.shape = 0; // Sine
    o.power = 0; // full level (no /10 ... /10k)
    o.outStart = o.outEnd = 128;
    return { o };
}
} // namespace fmws
