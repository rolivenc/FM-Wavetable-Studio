// Writes a Serum-ready wavetable: mono 32-bit float WAV, 2048-sample frames,
// with Xfer's 'clm ' chunk so Serum / Serum 2 / Vital read the frame size without any import setup.
#pragma once

#include <juce_core/juce_core.h>
#include "dsp/FmEngine.h"

namespace fmws
{
struct ExportOptions
{
    int numFrames = kNumFrames;   // 1..256, frames are resampled evenly from the 256 rendered
    bool normalize = true;        // peak to 0 dBFS like Serum's own exports
    bool removeDc = false;        // per-frame DC removal (off = identical shape to the original app)
    int interpolationFlag = 0;    // Serum clm flag: 0 none(as Serum writes) 1 linear 2-4 spectral
};

inline juce::MemoryBlock makeSerumWav (const float* frames256, int renderedFrames, const ExportOptions& opt)
{
    const int nf = juce::jlimit (1, renderedFrames, opt.numFrames);
    std::vector<float> data ((size_t) nf * kFrameSize);
    for (int f = 0; f < nf; ++f)
    {
        const int src = nf == 1 ? 0 : (int) std::lround ((double) f * (renderedFrames - 1) / (nf - 1));
        const float* s = frames256 + (size_t) src * kFrameSize;
        float* d = data.data() + (size_t) f * kFrameSize;
        double mean = 0;
        if (opt.removeDc) { for (int i = 0; i < kFrameSize; ++i) mean += s[i]; mean /= kFrameSize; }
        for (int i = 0; i < kFrameSize; ++i) d[i] = (float) (s[i] - mean);
    }
    if (opt.normalize)
    {
        float pk = 0; for (auto v : data) pk = std::max (pk, std::abs (v));
        if (pk > 1.0e-9f) { const float g = 1.0f / pk; for (auto& v : data) v *= g; }
    }

    juce::MemoryOutputStream out;
    auto u32 = [&] (uint32_t v) { out.writeInt ((int) v); };   // little endian
    auto u16 = [&] (uint16_t v) { out.writeShort ((short) v); };
    auto tag = [&] (const char* t) { out.write (t, 4); };

    juce::String clmText = "<!>2048 " + juce::String (juce::jlimit (0, 4, opt.interpolationFlag)) + "1000000 wavetable (www.xferrecords.com)";
    const auto clm = clmText.toStdString();
    const uint32_t clmSize = (uint32_t) clm.size();
    const uint32_t clmPadded = clmSize + (clmSize & 1);
    const uint32_t dataBytes = (uint32_t) (data.size() * sizeof (float));
    const uint32_t riffSize = 4 + (8 + 16) + (8 + clmPadded) + (8 + 4) + (8 + dataBytes);

    tag ("RIFF"); u32 (riffSize); tag ("WAVE");
    tag ("fmt "); u32 (16); u16 (3 /*IEEE float*/); u16 (1); u32 (44100); u32 (44100 * 4); u16 (4); u16 (32);
    tag ("clm "); u32 (clmSize); out.write (clm.data(), clmSize); if (clmSize & 1) out.writeByte (0);
    tag ("fact"); u32 (4); u32 ((uint32_t) data.size());
    tag ("data"); u32 (dataBytes); out.write (data.data(), dataBytes);
    return out.getMemoryBlock();
}

inline bool writeSerumWav (const juce::File& file, const float* frames, int renderedFrames, const ExportOptions& opt)
{
    auto mb = makeSerumWav (frames, renderedFrames, opt);
    file.getParentDirectory().createDirectory();
    return file.replaceWithData (mb.getData(), mb.getSize());
}
} // namespace fmws
