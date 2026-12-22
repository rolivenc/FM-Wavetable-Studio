// Engine tests: run FMWSTests; exit code 0 = all pass.
#include <juce_core/juce_core.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <random>
#include <cstring>
#include "dsp/FmEngine.h"
#include "dsp/WavetableBank.h"
#include "RecipeModel.h"
#include "WavExport.h"
#include "dsp/WavetableSynth.h"
#include "golden.inc"

using namespace fmws;
static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("FAIL %s:%d  ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static Osc fromRow (const int* t)
{
    Osc o; o.setLegacyWaveshape (t[0]); o.harmonic = (uint8_t) t[1];
    o.fmStart = (uint8_t) t[2]; o.fmEnd = (uint8_t) t[3]; o.fmCurve = (uint8_t) t[4];
    o.outStart = (uint8_t) t[5]; o.outEnd = (uint8_t) t[6]; o.outCurve = (uint8_t) t[7]; o.phaseInvert = t[8] != 0;
    return o;
}

// The original generator loop, one sample at a time, no caching or threads.
// The fast renderTable must give the same table.
static void referenceRender (const Recipe& recipe, float* out)
{
    std::vector<const Osc*> oscs;
    for (auto& o : recipe) if (! o.mute) oscs.push_back (&o);
    for (int f = 0; f < kNumFrames; ++f)
    {
        double total = 0;
        for (auto* o : oscs) total += feedAt (o->outStart, o->outEnd, o->outCurve, f);
        for (int n = 0; n < kFrameSize; ++n)
        {
            if (total <= 0.0) { out[(size_t) f * kFrameSize + (size_t) n] = 0.0f; continue; }
            const double x = (double) n / kFrameSize * kTwoPi;
            double sum = 0, prevOut = 0, prevFm = 0;
            for (auto* o : oscs)
            {
                const double v = oscValue (o->shape, o->power, x * (o->harmonic + 1) + prevOut * prevFm * kFmIndex, o->phaseInvert);
                sum += v * (feedAt (o->outStart, o->outEnd, o->outCurve, f) / total);
                prevOut = v; prevFm = feedAt (o->fmStart, o->fmEnd, o->fmCurve, f);
            }
            out[(size_t) f * kFrameSize + (size_t) n] = (float) sum;
        }
    }
}

// level of one frequency in the left channel, skipping the first tenth or so (the attack)
static double levelAt (const juce::AudioBuffer<float>& b, double hz, double sr, int from)
{
    double re = 0, im = 0;
    for (int i = from; i < b.getNumSamples(); ++i) { const double ph = kTwoPi * hz * i / sr; re += b.getSample (0, i) * std::cos (ph); im += b.getSample (0, i) * std::sin (ph); }
    return std::sqrt (re * re + im * im) / (b.getNumSamples() - from);
}

static Recipe randomRecipe (std::mt19937& g, int n)
{
    Recipe r ((size_t) n);
    for (auto& o : r)
    {
        o.shape = (uint8_t) (g() % kNumShapes); o.power = (uint8_t) (g() % 3); o.harmonic = (uint8_t) (g() % 8);
        o.fmStart = (uint8_t) (g() % 256); o.fmEnd = g() % 2 ? o.fmStart : (uint8_t) (g() % 256); o.fmCurve = (uint8_t) (g() % kNumCurves);
        o.outStart = (uint8_t) (g() % 3 == 0 ? 0 : g() % 256); o.outEnd = g() % 2 ? o.outStart : (uint8_t) (g() % 256); o.outCurve = (uint8_t) (g() % kNumCurves);
        o.phaseInvert = g() % 4 == 0; o.mute = g() % 8 == 0;
    }
    return r;
}

int main()
{
    std::vector<float> table ((size_t) kNumFrames * kFrameSize);

    // 1. matches the original C# generator
    double worst = 0;
    for (auto& g : kGolden)
    {
        Recipe r; for (auto& o : g.oscs) r.push_back (fromRow (o.t));
        renderTable (r, table.data());
        for (size_t i = 0; i < g.at.size(); ++i)
        {
            const float mine = table[(size_t) g.at[i][0] * kFrameSize + (size_t) g.at[i][1]];
            worst = std::max (worst, (double) std::abs (mine - g.v[i]));
        }
    }
    CHECK (worst < 1.0e-4, "golden mismatch vs original app: %g", worst);
    std::printf ("golden: worst diff vs original app = %g\n", worst);

    // 2. no NaN when all output feeds are zero (the original produced NaN here)
    {
        Osc o; o.outStart = o.outEnd = 0;
        renderTable ({ o }, table.data());
        bool finite = true; for (auto v : table) finite &= std::isfinite (v);
        CHECK (finite, "zero-output recipe produced NaN/inf");
    }

    // 3. every shape/power combination is finite and within [-1, 1]
    for (int s = 0; s < kNumShapes; ++s)
        for (int p = 0; p < kNumPowers; ++p)
            for (int n = 0; n < kFrameSize; ++n)
            {
                const double v = oscValue (s, p, n * kTwoPi / kFrameSize, false);
                if (! std::isfinite (v) || std::abs (v) > 1.0 + 1e-9) { CHECK (false, "shape %d power %d out of range at %d: %g", s, p, n, v); break; }
            }

    // 4. /10 powers really are /10 steps
    CHECK (std::abs (oscValue (0, 1, kPi / 2, false) - 0.1) < 1e-12, "/10 power wrong");
    CHECK (std::abs (oscValue (0, 4, kPi / 2, false) - 0.0001) < 1e-12, "/10k power wrong");

    // 5. band-limited bank: level 0 reconstructs a saw (minus DC), high levels hold no high harmonics
    {
        Osc o; o.shape = 3; o.outStart = o.outEnd = 255;
        WavetableBank bank; bank.raw.resize (table.size());
        renderTable ({ o }, bank.raw.data());
        CHECK (bank.build ([] { return false; }), "bank build aborted");
        double err = 0, mean = 0;
        for (int i = 0; i < kFrameSize; ++i) mean += bank.raw[(size_t) i];
        mean /= kFrameSize;
        const float* l0 = bank.level (0, 0);
        for (int i = 5; i < kFrameSize - 5; ++i) err = std::max (err, std::abs (l0[i] - (bank.raw[(size_t) i] - mean)));
        CHECK (err < 0.05, "level 0 differs from raw saw away from the edge: %g", err); // Gibbs near the jump only
        const float* l10 = bank.level (10, 0); // 1 harmonic -> a sine
        double se = 0, pk = 0;
        for (int i = 0; i < kFrameSize; ++i) pk = std::max (pk, (double) std::abs (l10[i]));
        for (int i = 0; i < kFrameSize; ++i) se = std::max (se, std::abs (l10[i] - pk * std::sin (i * kTwoPi / kFrameSize)));
        CHECK (se < 1e-3, "top mip level is not a pure sine: %g", se);
        CHECK (l0[kFrameSize] == l0[0], "guard sample missing");
    }

    // 6. Serum WAV: header, clm chunk, 256 x 2048 float frames, normalized
    {
        Osc o; o.outStart = o.outEnd = 100; o.power = 2;
        renderTable ({ o }, table.data());
        auto mb = makeSerumWav (table.data(), kNumFrames, ExportOptions());
        auto* d = static_cast<const char*> (mb.getData());
        CHECK (std::memcmp (d, "RIFF", 4) == 0 && std::memcmp (d + 8, "WAVE", 4) == 0, "not a RIFF/WAVE");
        const std::string head (d, 120), text = "<!>2048 01000000 wavetable (www.xferrecords.com)";
        CHECK (head.compare (36, 4, "clm ") == 0 && head.compare (44, text.size(), text) == 0 && (unsigned char) d[40] == text.size(), "clm chunk missing/misplaced");
        const size_t expect = 12 + 24 + 8 + 48 + 12 + 8 + (size_t) kNumFrames * kFrameSize * 4;
        CHECK (mb.getSize() == expect, "size %d expected %d", (int) mb.getSize(), (int) expect);
        const float* samples = reinterpret_cast<const float*> (d + (mb.getSize() - (size_t) kNumFrames * kFrameSize * 4));
        float pk = 0; for (int i = 0; i < kNumFrames * kFrameSize; ++i) pk = std::max (pk, std::abs (samples[i]));
        CHECK (std::abs (pk - 1.0f) < 1e-6, "not normalized: %g", pk);
    }

    // 7. legacy XML round trip (old app's format)
    {
        Recipe r; for (auto& o : kGolden[0].oscs) r.push_back (fromRow (o.t));
        r[1].mute = true;
        auto xml = recipeToLegacyXml (r, "Test");
        Recipe back; juce::String name;
        auto reparsed = juce::XmlDocument::parse (xml->toString());
        CHECK (reparsed && legacyXmlToRecipe (*reparsed, back, name), "xml parse failed");
        CHECK (name == "Test" && back.size() == r.size(), "xml name/size");
        for (size_t i = 0; i < r.size() && i < back.size(); ++i)
            CHECK (back[i].legacyWaveshape() == r[i].legacyWaveshape() && back[i].fmEnd == r[i].fmEnd
                   && back[i].outCurve == r[i].outCurve && back[i].mute == r[i].mute, "osc %d differs", (int) i);
        // file written by the original app (True/False capitalised, no Name)
        const char* old = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><WavetableRecipe><Osc><Waveshape>175</Waveshape>"
                          "<Harmonic>2</Harmonic><StartingFeedNext>10</StartingFeedNext><EndingFeedNext>200</EndingFeedNext>"
                          "<FeedNextMorphShape>3</FeedNextMorphShape><StartingFeedOut>128</StartingFeedOut><EndingFeedOut>128</EndingFeedOut>"
                          "<FeedOutMorphShape>0</FeedOutMorphShape><EqualFeedNext>False</EqualFeedNext><EqualFeedOut>True</EqualFeedOut>"
                          "<PhaseInvert>True</PhaseInvert></Osc></WavetableRecipe>";
        auto ox = juce::XmlDocument::parse (old);
        CHECK (ox && legacyXmlToRecipe (*ox, back, name) && back.size() == 1 && back[0].shape == 35 && back[0].power == 0
               && back[0].harmonic == 2 && back[0].fmEnd == 200 && ! back[0].linkFm && back[0].phaseInvert, "old-format file not read");
    }

    // 7b. Soundkiller shapes survive a recipe save/load (stored by name; old app sees a sine)
    {
        Recipe r (2);
        r[0].shape = (uint8_t) (kNumLegacyShapes + sk::VowelA); r[0].power = 2; r[0].outStart = r[0].outEnd = 200;
        r[1].shape = (uint8_t) (kNumShapes - 1);                r[1].power = 0;
        auto xml = recipeToLegacyXml (r, "SK");
        Recipe back; juce::String name;
        auto re = juce::XmlDocument::parse (xml->toString());
        CHECK (re && legacyXmlToRecipe (*re, back, name) && back.size() == 2
               && back[0].shape == r[0].shape && back[0].power == 2 && back[1].shape == r[1].shape, "SK shape xml round trip");
        CHECK (r[0].legacyWaveshape() == 2, "SK shape fallback for the old app should be sine (/100 kept)");
    }

    // 7c. the shape menu lists every shape exactly once
    {
        std::vector<int> seen ((size_t) kNumShapes, 0);
        for (auto& grp : shapeLibrary())
            for (auto* n : grp.names)
            {
                bool found = false;
                for (int k = 0; k < kNumShapes; ++k) if (std::string (n) == shapeName (k)) { ++seen[(size_t) k]; found = true; }
                CHECK (found, "menu lists unknown shape '%s'", n);
            }
        for (int k = 0; k < kNumShapes; ++k) CHECK (seen[(size_t) k] == 1, "shape '%s' listed %d times", shapeName (k), seen[(size_t) k]);
    }

    // 8. abort works
    {
        Recipe r (8); for (auto& o : r) { o.outStart = o.outEnd = 100; o.fmStart = 50; }
        int calls = 0;
        CHECK (! renderTable (r, table.data(), [&] { return ++calls > 3; }), "render did not abort");
    }

    // 9. preview synth: finite, sane level, and a high note stays band-limited (no energy above Nyquist folds back)
    {
        Osc o; o.shape = 2; o.outStart = o.outEnd = 255; // square: worst case for aliasing
        WavetableBank bank; bank.raw.resize (table.size());
        renderTable ({ o }, bank.raw.data()); bank.build ([] { return false; });
        WavetableSynth syn; syn.prepare (48000); syn.setBank (&bank);
        SynthParams sp; sp.gain = 1.0f; syn.setParams (sp);
        juce::AudioBuffer<float> buf (2, 48000); buf.clear();
        syn.noteOn (96, 1.0f); // C7 ~2093 Hz
        syn.render (buf, 0, 48000);
        float pk = 0; bool fin = true;
        for (int i = 0; i < 48000; ++i) { fin &= std::isfinite (buf.getSample (0, i)); pk = std::max (pk, std::abs (buf.getSample (0, i))); }
        CHECK (fin && pk > 0.3f && pk < 2.0f, "synth output bad: finite=%d peak=%g", (int) fin, pk);
        // DFT probe at an alias frequency of the 13th harmonic (13*2093 = 27209 -> folds to 20791 Hz)
        auto mag = [&] (double hz) { return levelAt (buf, hz, 48000.0, 4800); };
        const double fund = mag (juce::MidiMessage::getMidiNoteInHertz (96)), alias = mag (48000.0 - 13 * juce::MidiMessage::getMidiNoteInHertz (96));
        CHECK (alias < fund * 0.003, "aliasing: fundamental %g alias %g", fund, alias);
        std::printf ("synth: C7 square fundamental %.4f, alias probe %.6f\n", fund, alias);

        // no top-end cutoff: E3 at 44.1 kHz used to lose everything above ~10.5 kHz
        WavetableSynth s2; s2.prepare (44100); s2.setBank (&bank); s2.setParams (sp);
        juce::AudioBuffer<float> b2 (2, 44100); b2.clear();
        s2.noteOn (52, 1.0f); s2.render (b2, 0, 44100);
        auto mag2 = [&] (double hz) { return levelAt (b2, hz, 44100.0, 4410); };
        const double fE = juce::MidiMessage::getMidiNoteInHertz (52);
        const double h1 = mag2 (fE), h91 = mag2 (91 * fE), h111 = mag2 (111 * fE); // ~15 kHz and ~18.3 kHz
        CHECK (h91 > h1 / 91 * 0.7 && h111 > h1 / 111 * 0.6, "E3 top end missing: h1 %g h91 %g h111 %g", h1, h91, h111);
        // every note C2..C6 keeps its harmonics up to ~18 kHz
        int worstNote = -1; double worstRatio = 1e9;
        for (int note = 36; note <= 84; ++note)
        {
            WavetableSynth s3; s3.prepare (44100); s3.setBank (&bank); s3.setParams (sp);
            juce::AudioBuffer<float> b3 (2, 11025); b3.clear();
            s3.noteOn (note, 1.0f); s3.render (b3, 0, 11025);
            const double f0 = juce::MidiMessage::getMidiNoteInHertz (note);
            int h = (int) (18000.0 / f0); if (h % 2 == 0) --h; // squares have odd harmonics
            auto m = [&] (double hz) { return levelAt (b3, hz, 44100.0, 2205); };
            const double ratio = (m (h * f0) / m (f0)) * h; // 1.0 = perfect
            if (ratio < worstRatio) { worstRatio = ratio; worstNote = note; }
        }
        CHECK (worstRatio > 0.6, "note %d loses its top end (ratio %g)", worstNote, worstRatio);
        std::printf ("synth: worst top-end ratio over C2..C6 = %.2f (note %d), 1.0 = perfect\n", worstRatio, worstNote);
        std::printf ("synth: E3 square h91/h1 = %.4f (ideal %.4f), h111/h1 = %.4f (ideal %.4f)\n", h91 / h1, 1.0 / 91, h111 / h1, 1.0 / 111);
    }

    // 9b. a very high note with stacked pitch modulation runs faster than the sample rate: it must not read outside the table
    {
        WavetableBank bank; bank.raw.resize (table.size());
        renderTable (defaultRecipe(), bank.raw.data()); bank.build ([] { return false; });
        WavetableSynth syn; syn.prepare (44100); syn.setBank (&bank);
        SynthParams sp; sp.position = 1.0f; sp.transpose = 24.0f; sp.modWheel = 1.0f; sp.gain = 1.0f;
        sp.mods[0] = { srcModWheel, dstPitch, 1.0f }; sp.mods[1] = { srcVelocity, dstPitch, 1.0f };
        syn.setParams (sp); syn.noteOn (120, 1.0f);
        juce::AudioBuffer<float> buf (2, 512); float pk = 0;
        for (int k = 0; k < 400; ++k) { buf.clear(); syn.render (buf, 0, 512); pk = std::max (pk, buf.getMagnitude (0, 512)); }
        CHECK (std::isfinite (pk) && pk < 1.5f, "extreme pitch reads outside the table: peak %g", pk);
    }

    // 10. modulation: ENV 2 and LFO move the table position, mod wheel scales level
    {
        Osc o; o.shape = 3; o.outStart = o.outEnd = 255;
        WavetableBank bank; bank.raw.resize (table.size());
        renderTable ({ o }, bank.raw.data()); bank.build ([] { return false; });
        WavetableSynth syn; syn.prepare (48000); syn.setBank (&bank);
        SynthParams sp; sp.position = 0.0f; sp.env2Attack = 0.05f; sp.env2Decay = 0.5f; sp.env2Sustain = 0.0f;
        sp.mods[0] = { srcEnv2, dstPosition, 0.8f };
        syn.setParams (sp);
        juce::AudioBuffer<float> buf (2, 2400); buf.clear();
        syn.noteOn (60, 1.0f);
        syn.render (buf, 0, 2400); // 50 ms: end of attack
        const float atPeak = syn.displayPosition.load();
        CHECK (atPeak > 0.7f && atPeak <= 0.81f, "env2 -> position at attack peak: %g", atPeak);
        for (int k = 0; k < 40; ++k) { buf.clear(); syn.render (buf, 0, 2400); }
        CHECK (syn.displayPosition.load() < 0.05f, "env2 -> position after decay: %g", syn.displayPosition.load());

        // unipolar (default): LFO sweeps from the knob upward only, full depth used
        sp.mods[0] = { srcLfo, dstPosition, 0.5f, false }; sp.position = 0.25f; sp.lfoHz = 2.0f; sp.lfoShape = lfoSine;
        syn.setParams (sp);
        float ulo = 1, uhi = 0;
        for (int k = 0; k < 20; ++k) { buf.clear(); syn.render (buf, 0, 2400); ulo = std::min (ulo, syn.displayPosition.load()); uhi = std::max (uhi, syn.displayPosition.load()); }
        CHECK (ulo > 0.24f && ulo < 0.3f && uhi > 0.7f && uhi < 0.76f, "unipolar lfo range %g..%g", ulo, uhi);
        // bipolar: swings both ways around the knob
        sp.mods[0] = { srcLfo, dstPosition, 0.5f, true }; sp.position = 0.5f;
        syn.setParams (sp);
        float lo = 1, hi = 0;
        for (int k = 0; k < 20; ++k) { buf.clear(); syn.render (buf, 0, 2400); lo = std::min (lo, syn.displayPosition.load()); hi = std::max (hi, syn.displayPosition.load()); }
        CHECK (lo < 0.1f && hi > 0.9f, "bipolar lfo -> position range %g..%g", lo, hi);
        std::printf ("mod: unipolar lfo %.2f..%.2f\n", ulo, uhi);
        std::printf ("mod: env2 peak pos %.3f, lfo range %.2f..%.2f\n", atPeak, lo, hi);
    }

    // 11. fast renderer == the original sample-by-sample loop (random recipes: morphing, static, muted, silent oscs)
    {
        std::mt19937 g (7);
        std::vector<float> ref (table.size());
        double worstRef = 0;
        for (int k = 0; k < 12; ++k)
        {
            const auto r = randomRecipe (g, 1 + k % 6);
            renderTable (r, table.data());
            referenceRender (r, ref.data());
            for (size_t i = 0; i < table.size(); ++i) worstRef = std::max (worstRef, (double) std::abs (table[i] - ref[i]));
        }
        CHECK (worstRef < 1.0e-6, "fast renderer differs from the reference loop: %g", worstRef);
        std::printf ("renderer: worst diff vs reference loop = %g\n", worstRef);
    }

    // 12. speed report (not a pass/fail check): time from an edit to a playable table
    {
        auto ms = [] (auto&& fn) { double best = 1e9; for (int i = 0; i < 3; ++i) { auto t0 = std::chrono::steady_clock::now(); fn(); best = std::min (best, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count()); } return best; };
        std::mt19937 g (1);
        Recipe heavy = randomRecipe (g, 16);
        for (auto& o : heavy) o.mute = false;
        Recipe outMorph (6);
        for (int i = 0; i < 6; ++i) { auto& o = outMorph[(size_t) i]; o.shape = (uint8_t) ((i * 7) % kNumLegacyShapes); o.harmonic = (uint8_t) i; o.fmStart = o.fmEnd = 80; o.outStart = 0; o.outEnd = 255; o.outCurve = (uint8_t) (i % 9); }
        const std::pair<const char*, Recipe> cases[] = { { "default recipe", defaultRecipe() }, { "6 osc, level morph", outMorph }, { "16 osc, full FM morph", heavy } };
        for (auto& [name, r] : cases)
        {
            WavetableBank bank; bank.raw.resize (table.size());
            const double tRender = ms ([&] { renderTable (r, bank.raw.data()); });
            const double tBank   = ms ([&] { bank.build ([] { return false; }); });
            const double t16 = ms ([&] { renderTable (r, bank.raw.data(), kNumFrames, 16); });
            std::printf ("speed: %-22s render %7.2f ms + band-limit %6.2f ms | 16x anti-alias render %8.2f ms\n", name, tRender, tBank, t16);
        }
    }

    // 13. anti-aliasing (oversampled + band-limited render)
    {
        // error of a table vs a reference, in dB of the reference's energy, DC ignored per frame
        auto errDb = [] (const std::vector<float>& ref, const std::vector<float>& t)
        {
            double e = 0, p = 0;
            for (int f = 0; f < kNumFrames; ++f)
            {
                double ma = 0, mb = 0;
                for (int i = 0; i < kFrameSize; ++i) { ma += ref[(size_t) f * kFrameSize + i]; mb += t[(size_t) f * kFrameSize + i]; }
                ma /= kFrameSize; mb /= kFrameSize;
                for (int i = 0; i < kFrameSize; ++i)
                {
                    const double a = ref[(size_t) f * kFrameSize + i] - ma, b = t[(size_t) f * kFrameSize + i] - mb;
                    e += (a - b) * (a - b); p += a * a;
                }
            }
            return 10.0 * std::log10 (e / p + 1e-30);
        };
        std::vector<float> ref (table.size()), t1 (table.size()), t16 (table.size()), t16p (table.size());

        // a plain sine has nothing to alias: band-limiting must leave it (practically) alone
        {
            Osc o; o.harmonic = 4; o.outStart = o.outEnd = 255;
            renderTable ({ o }, t1.data(), kNumFrames, 1);
            renderTable ({ o }, t16.data(), kNumFrames, 16);
            double d = 0; for (size_t i = 0; i < t1.size(); ++i) d = std::max (d, (double) std::abs (t1[i] - t16[i]));
            CHECK (d < 1e-4, "anti-alias changed a pure sine: %g", d); // only the sigma roll-off: sinc(4/1024) = 0.99997
        }

        // sine -> saw FM: at 1x almost all of it is fold-back; 16x must get close to a 128x reference
        Osc m; m.shape = 0; m.harmonic = 7; m.fmStart = 0; m.fmEnd = 255;
        Osc c; c.shape = 3; c.harmonic = 1; c.outStart = c.outEnd = 255;
        const Recipe fmr { m, c };
        renderTable (fmr, ref.data(), kNumFrames, 128);
        renderTable (fmr, t1.data(), kNumFrames, 1);
        renderTable (fmr, t16.data(), kNumFrames, 16);
        const double e1 = errDb (ref, t1), e16 = errDb (ref, t16);
        CHECK (e1 > -6.0, "1x should alias heavily on this recipe (got %g dB)", e1);
        CHECK (e16 < -20.0, "16x not clean enough: %g dB", e16);
        std::printf ("anti-alias: sine->saw FM error vs 128x ref: 1x %.1f dB, 16x %.1f dB\n", e1, e16);

        // rendering is deterministic (threads split the frames when FM morphs)
        renderTable (fmr, t16p.data(), kNumFrames, 16);
        CHECK (std::memcmp (t16.data(), t16p.data(), t16.size() * sizeof (float)) == 0, "oversampled render not deterministic");

        // static FM (oscillators computed once, then only mixed) is band-limited too
        {
            Osc sm = m; sm.fmStart = sm.fmEnd = 180; Osc sc = c; sc.outStart = 0; sc.outEnd = 255;
            renderTable ({ sm, sc }, ref.data(), kNumFrames, 128);
            renderTable ({ sm, sc }, t1.data(), kNumFrames, 1);
            renderTable ({ sm, sc }, t16.data(), kNumFrames, 16);
            const double s1 = errDb (ref, t1), s16 = errDb (ref, t16);
            CHECK (s16 < -20.0 && s16 < s1 - 15.0, "static-FM anti-alias: 1x %g dB, 16x %g dB", s1, s16);
        }

        // an oversampled render still aborts
        int calls = 0;
        CHECK (! renderTable (fmr, t16p.data(), [&] { return ++calls > 5; }, kNumFrames, 16), "oversampled render did not abort");

        // the golden recipes stay finite and in range when band-limited (Gibbs overshoot is small)
        float pk = 0;
        for (auto& g : kGolden)
        {
            Recipe r; for (auto& o : g.oscs) r.push_back (fromRow (o.t));
            renderTable (r, t16.data(), kNumFrames, 16);
            for (auto v : t16) { CHECK (std::isfinite (v), "band-limited NaN"); pk = std::max (pk, std::abs (v)); }
        }
        CHECK (pk < 1.05f, "band-limited overshoot too large: %g", pk);

        // basic shapes stay clean: a square must not ring (Gibbs) or ripple on its flat parts
        for (int shape : { 2, 3 }) // 2 = square, 3 = saw
        {
            Osc o; o.shape = (uint8_t) shape; o.outStart = o.outEnd = 255;
            renderTable ({ o }, t1.data(), 1, 1);
            renderTable ({ o }, t16.data(), 1, 16);
            float over = 0, ripple = 0;
            for (int i = 0; i < kFrameSize; ++i)
            {
                over = std::max (over, std::abs (t16[(size_t) i]) - 1.0f);
                // away from the jumps (within 24 samples of i = 0, 1024, 2048) the clean table must match the plain one
                const int d = std::min ({ i, std::abs (i - kFrameSize / 2), kFrameSize - i });
                if (d >= 24) ripple = std::max (ripple, std::abs (t16[(size_t) i] - t1[(size_t) i]));
            }
            CHECK (over < 0.02f, "shape %d overshoots its edges by %g", shape, over);
            CHECK (ripple < 0.002f, "shape %d ripples on its flat/straight parts: %g", shape, ripple);
            std::printf ("anti-alias: shape %d edge overshoot %.4f, flat-part ripple %.5f\n", shape, over, ripple);
        }
    }

    std::printf (failures == 0 ? "ALL TESTS PASSED\n" : "%d FAILURE(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
