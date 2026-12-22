// Soundkiller shape library - original shapes for FM Wavetable Studio (Rafael Olivencia, 2026).
// Every shape takes a phase in [0, 2pi) and returns a value in [-1, 1].
// Shapes that are expensive to compute (additive / formant) are rendered once into a
// 2048-point single-cycle table and read back with linear interpolation.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fmws::sk
{
constexpr double twoPi = 6.283185307179586476925286766559;
constexpr double pi    = 3.1415926535897932384626433832795;

enum Shape
{
    RectSine = 0, HalfSine, Pulse25, Pulse12, Trapezoid, SoftSquare,
    FoldSoft, FoldHard, SyncSaw15, SyncSaw25, SyncSine15, SharkFin, ExpRamp,
    Organ, VowelA, VowelE, VowelO, VowelU, HarmNoise, SawSquare,
    numShapes
};

inline const char* name (int s)
{
    static const char* n[numShapes] = {
        "Rect Sine", "Half Sine", "Pulse 25", "Pulse 12", "Trapezoid", "Soft Square",
        "Fold Soft", "Fold Hard", "Sync Saw 1.5", "Sync Saw 2.5", "Sync Sine 1.5", "Shark Fin", "Exp Ramp",
        "Organ", "Vowel A", "Vowel E", "Vowel O", "Vowel U", "Harm Noise", "Saw Square" };
    return s >= 0 && s < numShapes ? n[s] : "?";
}

// ---- single-cycle tables for the additive shapes ----
struct Table
{
    static constexpr int N = 2048;
    std::array<float, N + 1> d {};

    template <typename Fn> static Table build (Fn harmonicAmp, int maxHarm, uint32_t phaseSeed = 0)
    {
        Table t;
        std::vector<double> acc (N, 0.0);
        uint32_t rng = phaseSeed;
        for (int h = 1; h <= maxHarm; ++h)
        {
            const double a = harmonicAmp (h);
            if (a == 0.0) continue;
            double ph = 0.0;
            if (phaseSeed != 0) { rng = rng * 1664525u + 1013904223u; ph = (rng >> 8) / double (1u << 24) * twoPi; }
            for (int i = 0; i < N; ++i) acc[(size_t) i] += a * std::sin (h * twoPi * i / N + ph);
        }
        double peak = 1e-12;
        for (auto v : acc) peak = std::max (peak, std::abs (v));
        for (int i = 0; i < N; ++i) t.d[(size_t) i] = (float) (acc[(size_t) i] / peak);
        t.d[N] = t.d[0];
        return t;
    }

    double read (double x) const
    {
        const double p = x / twoPi * N;
        const int i = (int) p;
        const double f = p - i;
        const int i0 = ((i % N) + N) % N;
        return d[(size_t) i0] + (d[(size_t) i0 + 1] - d[(size_t) i0]) * f;
    }
};

// Formant "vowel": harmonics of a 110 Hz voice, weighted by two resonant peaks and a gentle tilt
inline Table vowel (double f1, double f2, double bw1 = 90.0, double bw2 = 140.0)
{
    return Table::build ([=] (int h)
    {
        const double f = 110.0 * h;
        const double r1 = std::exp (-0.5 * std::pow ((f - f1) / bw1, 2.0));
        const double r2 = 0.65 * std::exp (-0.5 * std::pow ((f - f2) / bw2, 2.0));
        return (r1 + r2 + 0.04) / std::sqrt ((double) h);
    }, 40);
}

inline const Table& table (int s)
{
    static const Table organ = Table::build ([] (int h)
    {   // drawbars 8', 4', 2 2/3', 2'  ->  harmonics 1, 2, 3, 4 (plus a touch of 6 and 8)
        switch (h) { case 1: return 1.0; case 2: return 0.55; case 3: return 0.42; case 4: return 0.3; case 6: return 0.12; case 8: return 0.08; default: return 0.0; }
    }, 8);
    static const Table vA = vowel (800, 1150), vE = vowel (530, 1840), vO = vowel (450, 800), vU = vowel (325, 700);
    static const Table noise = Table::build ([] (int h) { return 1.0 / std::sqrt ((double) h); }, 96, 0x5eedu);
    switch (s)
    {
        case Organ:  return organ;
        case VowelA: return vA;
        case VowelE: return vE;
        case VowelO: return vO;
        case VowelU: return vU;
        default:     return noise;
    }
}

inline double wrap (double x)
{
    if (x >= 0 && x < twoPi) return x; // almost every call: no fmod needed
    x = std::fmod (x, twoPi);
    return x < 0 ? x + twoPi : x;
}

inline double value (int s, double x)
{
    x = wrap (x);
    const double t = x / twoPi; // 0..1
    switch (s)
    {
        case RectSine:   return 2.0 * std::abs (std::sin (x)) - 1.0;
        case HalfSine:   return x < pi ? 2.0 * std::sin (x) - 1.0 : -1.0;
        case Pulse25:    return t < 0.25 ? 1.0 : -1.0;
        case Pulse12:    return t < 0.125 ? 1.0 : -1.0;
        case Trapezoid:
        {
            const double tri = 1.0 - 4.0 * std::abs (t - 0.5);       // -1..1 triangle (peak at t = .5)
            return std::max (-1.0, std::min (1.0, -2.0 * tri));       // flattened top and bottom
        }
        case SoftSquare: return std::tanh (4.0 * std::sin (x)) / std::tanh (4.0);
        case FoldSoft:   return std::sin (2.2 * std::sin (x));
        case FoldHard:   return std::sin (5.5 * std::sin (x));
        case SyncSaw15:  return 1.0 - 2.0 * std::fmod (t * 1.5, 1.0);
        case SyncSaw25:  return 1.0 - 2.0 * std::fmod (t * 2.5, 1.0);
        case SyncSine15: return std::sin (1.5 * x);
        case SharkFin:
        {
            if (t < 0.5) return 2.0 * (1.0 - std::exp (-6.0 * t * 2.0)) / (1.0 - std::exp (-6.0)) - 1.0;
            const double u = (t - 0.5) * 2.0;
            return 1.0 - 2.0 * (1.0 - std::exp (-6.0 * u)) / (1.0 - std::exp (-6.0));
        }
        case SawSquare:  return 0.5 * ((1.0 - 2.0 * t) + (t < 0.5 ? 1.0 : -1.0)); // falling saw + square, half each
        case ExpRamp:    return 2.0 * (std::exp (4.0 * t) - 1.0) / (std::exp (4.0) - 1.0) - 1.0;
        default:         return table (s).read (x);
    }
}
} // namespace fmws::sk
