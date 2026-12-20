// Band-limited copies of every frame so the preview synth never aliases.
// Level k keeps harmonics 1 .. (1024 >> k). Level 0 is the full table (same data Serum receives).
#pragma once

#include <juce_dsp/juce_dsp.h>
#include "FmEngine.h"

namespace fmws
{
struct WavetableBank
{
    static constexpr int kLevels = 11; // 1024, 512, ... 1 harmonics

    int numFrames = kNumFrames;
    std::vector<float> raw;                    // numFrames * kFrameSize, unfiltered (what gets exported)
    std::vector<float> levels;                 // kLevels * numFrames * (kFrameSize + 1), +1 guard sample for interpolation
    float peak = 0.0f;
    uint64_t generation = 0;

    const float* level (int lvl, int frame) const noexcept
    {
        return levels.data() + ((size_t) lvl * numFrames + (size_t) frame) * (kFrameSize + 1);
    }

    // Builds the mip levels from `raw`. Returns false if aborted.
    template <typename AbortFn>
    bool build (AbortFn shouldAbort)
    {
        constexpr int order = 11; // 2048
        juce::dsp::FFT fft (order);
        levels.assign ((size_t) kLevels * numFrames * (kFrameSize + 1), 0.0f);

        std::vector<float> spec (2 * kFrameSize), work (2 * kFrameSize);
        peak = 0.0f;
        for (auto v : raw) peak = std::max (peak, std::abs (v));

        for (int f = 0; f < numFrames; ++f)
        {
            if (shouldAbort()) return false;
            std::fill (spec.begin(), spec.end(), 0.0f);
            std::copy_n (raw.data() + (size_t) f * kFrameSize, kFrameSize, spec.begin());
            fft.performRealOnlyForwardTransform (spec.data(), true); // interleaved re/im, bins 0..N/2

            for (int lvl = 0; lvl < kLevels; ++lvl)
            {
                const int maxHarm = 1024 >> lvl;
                std::fill (work.begin(), work.end(), 0.0f);
                // keep DC? no - wavetable playback should be DC free, Serum removes it too
                for (int h = 1; h <= maxHarm && h < kFrameSize / 2; ++h)
                {
                    work[(size_t) 2 * h]     = spec[(size_t) 2 * h];
                    work[(size_t) 2 * h + 1] = spec[(size_t) 2 * h + 1];
                    // mirror for the inverse of a real signal
                    work[(size_t) 2 * (kFrameSize - h)]     =  spec[(size_t) 2 * h];
                    work[(size_t) 2 * (kFrameSize - h) + 1] = -spec[(size_t) 2 * h + 1];
                }
                fft.performRealOnlyInverseTransform (work.data());
                float* dst = levels.data() + ((size_t) lvl * numFrames + (size_t) f) * (kFrameSize + 1);
                std::copy_n (work.data(), kFrameSize, dst);
                dst[kFrameSize] = dst[0];
            }
        }
        return true;
    }
};
} // namespace fmws
