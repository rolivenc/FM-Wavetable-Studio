// Band-limiting for rendered frames (pure C++, no JUCE, so the engine stays unit-testable).
//
// A wavetable frame is one cycle of a periodic wave, so the cleanest way to get rid of aliasing is:
//   1. evaluate the cycle at N = 2048 * oversample points,
//   2. take its spectrum,
//   3. keep only the harmonics a 2048-sample frame can hold (DC .. 1023), fading the top ones out
//      with Lanczos sigma factors (see below),
//   4. inverse-transform back to 2048 samples.
//
// Why the fade: chopping the spectrum off hard at harmonic 1023 (a "brickwall") makes every sharp edge
// ring (Gibbs effect): a square overshoots its edges by ~18% and its flat parts get a fine ripple that
// looks like noise. Weighting harmonic h by sinc(h / 1024) (Lanczos sigma factors) takes the overshoot
// down to ~1% and leaves flat parts and straight lines clean, while removing slightly MORE aliasing.
// The cost is a gentle roll-off of the top harmonics (-1 dB at h=256, -4 dB at h=512), which for a
// 2048-sample table sits above 20 kHz for any note above ~40 Hz, and Serum's own mipmaps cut it anyway.
// Anything above harmonic 1023 is removed instead of folding back as inharmonic noise.
// What still folds is only energy above N - 1024 harmonics, which oversampling pushes far up.
#pragma once

#include <cmath>
#include <complex>
#include <vector>

namespace fmws
{
// In-place iterative radix-2 FFT. n must be a power of two. inverse = true does not scale.
class SimpleFft
{
public:
    explicit SimpleFft (int size = 0) { prepare (size); }

    void prepare (int newN)
    {
        if (newN == n) return;
        n = newN;
        twiddle.resize ((size_t) n / 2);
        for (int k = 0; k < n / 2; ++k)
            twiddle[(size_t) k] = std::polar (1.0, -2.0 * 3.141592653589793238462643383 * k / n);
        bitrev.resize ((size_t) n);
        int bits = 0; while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            bitrev[(size_t) i] = r;
        }
    }

    int size() const noexcept { return n; }

    void transform (std::complex<double>* d, bool inverse) const
    {
        for (int i = 0; i < n; ++i)
            if (i < bitrev[(size_t) i]) std::swap (d[i], d[bitrev[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    auto w = twiddle[(size_t) (j * step)];
                    if (inverse) w = std::conj (w);
                    const auto u = d[i + j], v = d[i + j + half] * w;
                    d[i + j] = u + v;
                    d[i + j + half] = u - v;
                }
        }
    }

private:
    int n = 0;
    std::vector<std::complex<double>> twiddle;
    std::vector<int> bitrev;
};

// Turns one oversampled cycle (n == outSize * k, k a power of two) into an outSize-sample cycle
// holding harmonics 0 .. outSize/2 - 1 only. Reuses its buffers between calls.
class CycleDecimator
{
public:
    void process (const double* in, int n, double* out, int outSize)
    {
        fftBig.prepare (n);
        fftSmall.prepare (outSize);
        big.assign (in, in + n);
        fftBig.transform (big.data(), false);

        small.assign ((size_t) outSize, {});
        const double scale = 1.0 / n; // forward unscaled + inverse unscaled -> divide by the big N
        const int top = outSize / 2;  // Nyquist bin of the output is dropped (it has no phase)
        if ((int) sigma.size() != top)
        {
            sigma.resize ((size_t) top);
            sigma[0] = 1.0;
            for (int h = 1; h < top; ++h)
            {
                const double a = 3.141592653589793238462643383 * h / top;
                sigma[(size_t) h] = std::sin (a) / a; // Lanczos sigma factor
            }
        }
        small[0] = big[0] * scale;
        for (int h = 1; h < top; ++h)
        {
            const double w = scale * sigma[(size_t) h];
            small[(size_t) h]             = big[(size_t) h] * w;
            small[(size_t) (outSize - h)] = big[(size_t) (n - h)] * w;
        }
        fftSmall.transform (small.data(), true);
        for (int i = 0; i < outSize; ++i) out[i] = small[(size_t) i].real();
    }

private:
    SimpleFft fftBig, fftSmall;
    std::vector<std::complex<double>> big, small;
    std::vector<double> sigma;
};
} // namespace fmws
