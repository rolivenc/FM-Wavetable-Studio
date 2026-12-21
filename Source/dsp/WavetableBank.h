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
    int oversample = 1;                        // anti-alias quality `raw` was rendered at (1 = original app)

    const float* level (int lvl, int frame) const noexcept
    {
        return levels.data() + ((size_t) lvl * numFrames + (size_t) frame) * (kFrameSize + 1);
    }

    // Builds the mip levels from `raw`. Returns false if aborted.
    // A frame identical to the one before reuses its levels, and a level is copied from the level
    // above when the harmonics it drops are silent, so simple tables skip most of the FFT work.
    template <typename AbortFn>
    bool build (AbortFn shouldAbort)
    {
        levels.resize ((size_t) kLevels * numFrames * (kFrameSize + 1));
        peak = 0.0f;
        for (auto v : raw) peak = std::max (peak, std::abs (v));

        return parallelFrames (numFrames, frameThreads (numFrames), shouldAbort, [&] (int from, int to, auto&& stop)
        {
            juce::dsp::FFT fft (11); // 2048, one per thread
            std::vector<float> spec (2 * kFrameSize), work (2 * kFrameSize);
            for (int f = from; f < to && ! stop(); ++f)
            {
                const float* src = raw.data() + (size_t) f * kFrameSize;
                if (f > from && std::equal (src, src + kFrameSize, src - kFrameSize))
                {
                    for (int lvl = 0; lvl < kLevels; ++lvl)
                        std::copy_n (level (lvl, f - 1), kFrameSize + 1, levelPtr (lvl, f));
                    continue;
                }

                std::fill (spec.begin(), spec.end(), 0.0f);
                std::copy_n (src, kFrameSize, spec.begin());
                fft.performRealOnlyForwardTransform (spec.data(), true); // interleaved re/im, bins 0..N/2

                float maxBin = 0.0f;
                for (int h = 1; h < kFrameSize / 2; ++h) maxBin = std::max (maxBin, std::abs (spec[(size_t) 2 * h]) + std::abs (spec[(size_t) 2 * h + 1]));
                const float silent = maxBin * 1.0e-7f; // -140 dB: dropping these changes nothing audible

                int prevMax = kFrameSize / 2 - 1;
                for (int lvl = 0; lvl < kLevels; ++lvl)
                {
                    const int maxHarm = std::min (1024 >> lvl, kFrameSize / 2 - 1);
                    float* dst = levelPtr (lvl, f);
                    if (lvl > 0)
                    {
                        float dropped = 0.0f;
                        for (int h = maxHarm + 1; h <= prevMax; ++h) dropped = std::max (dropped, std::abs (spec[(size_t) 2 * h]) + std::abs (spec[(size_t) 2 * h + 1]));
                        if (dropped <= silent) { std::copy_n (levelPtr (lvl - 1, f), kFrameSize + 1, dst); prevMax = maxHarm; continue; }
                    }
                    prevMax = maxHarm;

                    // DC removed: wavetable playback should be DC free, Serum removes it too
                    std::fill (work.begin(), work.end(), 0.0f);
                    for (int h = 1; h <= maxHarm; ++h)
                    {
                        work[(size_t) 2 * h]     = spec[(size_t) 2 * h];
                        work[(size_t) 2 * h + 1] = spec[(size_t) 2 * h + 1];
                        // mirror for the inverse of a real signal
                        work[(size_t) 2 * (kFrameSize - h)]     =  spec[(size_t) 2 * h];
                        work[(size_t) 2 * (kFrameSize - h) + 1] = -spec[(size_t) 2 * h + 1];
                    }
                    fft.performRealOnlyInverseTransform (work.data());
                    std::copy_n (work.data(), kFrameSize, dst);
                    dst[kFrameSize] = dst[0];
                }
            }
        });
    }

private:
    float* levelPtr (int lvl, int frame) noexcept { return const_cast<float*> (level (lvl, frame)); }
};
} // namespace fmws
