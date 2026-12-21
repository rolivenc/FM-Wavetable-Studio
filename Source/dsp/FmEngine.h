// FM Wavetable Studio - wavetable generation engine.
// Faithful port of the generator in Jesse Hufstetler's "Serum FM Wavetable Studio"
// (Glow Shrimp Software, 2015-2018), with two fixes:
//   * a frame whose output feeds are all zero renders silence instead of NaN
//   * an out-of-range waveshape renders silence (as the original did) but never crashes
// Pure C++ (no JUCE) so it can be unit tested on its own.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "ShapesSK.h"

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

inline double shapeRaw (int type, double x); // fwd

inline double wrapPhase (double x)
{
    // matches C#: x>=0 ? x % 2pi : 2pi + x % 2pi  (C# % keeps the dividend's sign, like fmod)
    return x >= 0 ? std::fmod (x, kTwoPi) : kTwoPi + std::fmod (x, kTwoPi);
}

inline double shapeRaw (int type, double x)
{
    x = wrapPhase (x);
    double r = 0;
    switch (type)
    {
        case 0:  r = std::sin (x); break;
        case 1:  x = std::fmod (x + kPi / 2, kTwoPi); r = (std::abs (x / kPi - 1) - .5) * -2; break;
        case 2:  r = x < kPi ? 1 : -1; break;
        case 3:  x = std::fmod (x + kPi, kTwoPi); r = x / kPi - 1; break;
        case 4:  r = (std::sin (x) * .8366 + std::sin (2 * x) * .0817 + std::sin (3 * x) * .05229 + std::sin (4 * x) * .02941) * 1.26; break;
        case 5:  x = std::fmod (x + kPi, kTwoPi); r = std::sin (.5 * x - kPi / 2); break;
        case 6:  x = std::fmod (x + kPi, kTwoPi); r = std::pow (x / kPi - 1, 11); break;
        case 7:  r = x < kPi ? 1 : -1; r *= std::pow ((-(std::fmod (x, kPi)) / kPi / 2 + .5) * 2, 11); break;
        case 8:  r = std::pow (std::abs (std::sin (x)), 2) * sgn (std::sin (x)); break;
        case 9:  r = std::pow (std::sin (x), 3); break;
        case 10: r = x < kPi / 10 ? 1 : -1; break;
        case 11: r = (std::sin (x) + std::sin (2 * x) + std::sin (4 * x)) * .445; break;
        case 12: r = (sgn (std::sin (x)) + sgn (std::sin (x * 2)) + sgn (std::sin (x * 4))) * (1.0 / 3); break;
        case 13:
            x = std::fmod (x + kPi, kTwoPi);
            r = (((std::floor (x / kPi / 2) - x / kPi / 2) + .5)
               + ((std::floor (x / kPi) - x / kPi) + .5)
               + ((std::floor (2 * x / kPi) - 2 * x / kPi) + .5)) * (2.0 / 3);
            break;
        case 14: r = (shapeRaw (10, x) + shapeRaw (10, x * 2) + shapeRaw (10, x * 4)) * (1.0 / 3); break;
        case 15: { double s = std::sin (x); r = sanitize (std::pow (std::abs (s), 0.5) * (s / std::abs (s))); break; }
        case 16: { double s = std::sin (x); r = sanitize (std::pow (std::abs (s), 1.0 / 3) * (s / std::abs (s))); break; }
        case 17: r = std::sin (std::floor (x * 8 / kPi) * kPi / 8.0); break;
        case 18: x = std::fmod (x + kPi, kTwoPi); r = (std::floor (x * 8 / kPi) * kPi / 8.0) / kPi - 1; break;
        case 19: r = (shapeRaw (1, x) + shapeRaw (1, x * 2) + shapeRaw (1, x * 4)) * (1.0 / 3); break;
        case 20: r = std::pow (std::sin (x / 2), 13.0); break;
        case 21: r = std::pow (std::sin ((std::floor (x * 8 / kPi) * kPi / 8.0) / 2), 13.0); break;
        case 22: r = std::sin (std::floor (x * 4 / kPi) * kPi / 4.0); break;
        case 23: r = std::sin (std::floor (x * 3 / kPi) * kPi / 3.0); break;
        case 24: x = std::fmod (x + kPi / 2, kTwoPi); r = (std::abs ((std::floor (x * 8 / kPi) * kPi / 8.0) / kPi - 1) - .5) * -2; break;
        case 25: x = std::fmod (x + kPi / 2, kTwoPi); r = (std::abs ((std::floor (x * 4 / kPi) * kPi / 4.0) / kPi - 1) - .5) * -2; break;
        case 26: x = std::fmod (x + kPi / 2, kTwoPi); r = (std::abs ((std::floor (x * 3 / kPi) * kPi / 3.0) / kPi - 1) - .5) * -2; break;
        case 27: r = std::pow (std::abs (shapeRaw (1, x)), 2);       if (x > kPi) r = -r; break;
        case 28: r = std::pow (std::abs (shapeRaw (1, x)), 3);       if (x > kPi) r = -r; break;
        case 29: r = std::pow (std::abs (shapeRaw (1, x)), 0.5);     if (x > kPi) r = -r; break;
        case 30: r = std::pow (std::abs (shapeRaw (1, x)), 1.0 / 3); if (x > kPi) r = -r; break;
        case 31: x = std::fmod (x + kPi * std::pow (0.5, 1.0 / 2.0) - kPi / 2, kTwoPi); r = (std::pow ((shapeRaw (1, x) + 1) / 2.0, 2) - 0.5) * 2; break;
        case 32: x = std::fmod (x + kPi * std::pow (0.5, 1.0 / 3.0) - kPi / 2, kTwoPi); r = (std::pow ((shapeRaw (1, x) + 1) / 2.0, 3) - 0.5) * 2; break;
        case 33: x = std::fmod (x + kPi * std::pow (0.5, 2.0) - kPi / 2, kTwoPi);       r = (std::pow ((shapeRaw (1, x) + 1) / 2.0, 0.5) - 0.5) * 2; break;
        case 34: x = std::fmod (x + kPi * std::pow (0.5, 3.0) - kPi / 2, kTwoPi);       r = (std::pow ((shapeRaw (1, x) + 1) / 2.0, 1.0 / 3.0) - 0.5) * 2; break;
        case 35:
        {
            double a = x / kPi - 1, b = -sgn (a);
            r = std::pow (1 - std::pow (std::abs (a), 0.5), 2);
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
    double p = numFrames > 1 ? (double) frame / (double) (numFrames - 1) : 0.0;
    p = curveProgress (curve, p);
    return (start / 255.0) * (1 - p) + (end / 255.0) * p;
}

// ---------------------------------------------------------------------------
// Table renderer. out must hold numFrames * kFrameSize floats.
// shouldAbort is polled once per frame so a newer edit can cancel a stale render.
// ---------------------------------------------------------------------------
template <typename AbortFn>
inline bool renderTable (const Recipe& recipe, float* out, AbortFn shouldAbort, int numFrames = kNumFrames)
{
    std::vector<const Osc*> oscs;
    for (auto& o : recipe) if (! o.mute) oscs.push_back (&o);

    std::vector<double> fm (oscs.size()), outGain (oscs.size());
    std::vector<int> harm (oscs.size());
    for (size_t i = 0; i < oscs.size(); ++i) harm[i] = oscs[i]->harmonic + 1;

    for (int f = 0; f < numFrames; ++f)
    {
        if (shouldAbort()) return false;
        float* frame = out + (size_t) f * kFrameSize;

        double total = 0;
        for (size_t i = 0; i < oscs.size(); ++i)
        {
            auto& o = *oscs[i];
            fm[i]      = feedAt (o.fmStart,  o.fmEnd,  o.fmCurve,  f, numFrames);
            outGain[i] = feedAt (o.outStart, o.outEnd, o.outCurve, f, numFrames);
            total += outGain[i];
        }

        if (total <= 0.0) // fix: original divided by zero here
        {
            std::fill (frame, frame + kFrameSize, 0.0f);
            continue;
        }

        for (int n = 0; n < kFrameSize; ++n)
        {
            const double x = (double) n / kFrameSize * kTwoPi;
            double sum = 0, prevOut = 0, prevFm = 0;
            for (size_t i = 0; i < oscs.size(); ++i)
            {
                auto& o = *oscs[i];
                const double v = oscValue (o.shape, o.power, x * harm[i] + prevOut * prevFm * kFmIndex, o.phaseInvert);
                sum += v * (outGain[i] / total);
                prevOut = v;
                prevFm  = fm[i];
            }
            frame[n] = (float) sum;
        }
    }
    return true;
}

inline bool renderTable (const Recipe& r, float* out, int numFrames = kNumFrames)
{
    return renderTable (r, out, [] { return false; }, numFrames);
}

// The recipe the original app opens with
inline Recipe defaultRecipe()
{
    Osc o;
    o.setLegacyWaveshape (175); // same start as the original: hidden shape 35 ("Curve Saw"), full level
    o.outStart = o.outEnd = 128;
    return { o };
}
} // namespace fmws
