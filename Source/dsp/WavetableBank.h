// Band-limited copies of every frame so the preview synth never aliases.
// Level k keeps harmonics 1 .. (1024 >> k). Level 0 is the full table (same data Serum receives).
#pragma once

#include <complex>
#include <juce_dsp/juce_dsp.h>
#include "FmEngine.h"

namespace fmws
{
struct WavetableBank
{
    static constexpr int kLevels = 11; // 1024, 512, ... 1 harmonics

    static constexpr size_t kStride = kFrameSize + 1; // samples per frame, +1 guard sample for interpolation

    int numFrames = kNumFrames;
    std::vector<float> raw;                    // numFrames * kFrameSize, unfiltered (what gets exported)
    std::vector<float> levels;                 // kLevels * numFrames * kStride
    float peak = 0.0f;
    int oversample = 1;                        // anti-alias quality `raw` was rendered at (1 = original app)

    const float* level (int lvl, int frame) const noexcept
    {
        return levels.data() + (size_t) (lvl * numFrames + frame) * kStride;
    }

    // Builds the mip levels from `raw`. Returns false if aborted.
    // A frame identical to the one before reuses its levels, and a level is copied from the level
    // above when the harmonics it drops are silent, so simple tables skip most of the FFT work.
    template <typename AbortFn>
    bool build (AbortFn shouldAbort)
    {
        levels.resize ((size_t) (kLevels * numFrames) * kStride);
        peak = 0.0f;
        for (auto v : raw) peak = std::max (peak, std::abs (v));

        return parallelFrames (numFrames, frameThreads (numFrames), shouldAbort, [&] (int from, int to, auto&& stop)
        {
            juce::dsp::FFT fft (11); // 2048, one per thread
            constexpr size_t N = kFrameSize;
            std::vector<std::complex<float>> spec (N), work (N);
            auto* specF = reinterpret_cast<float*> (spec.data());
            auto* workF = reinterpret_cast<float*> (work.data());
            auto loudest = [&] (int from1, int to1) // biggest bin in [from1, to1]
            {
                float m = 0.0f;
                for (auto h = (size_t) from1; h <= (size_t) to1; ++h) m = std::max (m, std::abs (spec[h].real()) + std::abs (spec[h].imag()));
                return m;
            };

            for (int f = from; f < to && ! stop(); ++f)
            {
                const float* src = raw.data() + (size_t) f * N;
                if (f > from && std::equal (src, src + N, src - N))
                {
                    for (int lvl = 0; lvl < kLevels; ++lvl) std::copy_n (level (lvl, f - 1), kStride, levelPtr (lvl, f));
                    continue;
                }

                std::fill (spec.begin(), spec.end(), std::complex<float>());
                std::copy_n (src, N, specF);
                fft.performRealOnlyForwardTransform (specF, true); // bins 0..N/2

                int prevMax = kFrameSize / 2 - 1;
                const float silent = loudest (1, prevMax) * 1.0e-7f; // -140 dB: dropping these changes nothing audible

                for (int lvl = 0; lvl < kLevels; ++lvl)
                {
                    const int maxHarm = std::min (1024 >> lvl, kFrameSize / 2 - 1);
                    float* dst = levelPtr (lvl, f);
                    const bool same = lvl > 0 && loudest (maxHarm + 1, prevMax) <= silent;
                    prevMax = maxHarm;
                    if (same) { std::copy_n (levelPtr (lvl - 1, f), kStride, dst); continue; }

                    // DC removed: wavetable playback should be DC free, Serum removes it too
                    std::fill (work.begin(), work.end(), std::complex<float>());
                    for (size_t h = 1; h <= (size_t) maxHarm; ++h)
                    {
                        work[h] = spec[h];
                        work[N - h] = std::conj (spec[h]); // mirror for the inverse of a real signal
                    }
                    fft.performRealOnlyInverseTransform (workF);
                    std::copy_n (workF, N, dst);
                    dst[N] = dst[0];
                }
            }
        });
    }

private:
    float* levelPtr (int lvl, int frame) noexcept { return const_cast<float*> (level (lvl, frame)); }
};
} // namespace fmws
