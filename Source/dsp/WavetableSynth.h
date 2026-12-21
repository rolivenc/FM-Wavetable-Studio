// Polyphonic preview synth: plays the current table at any MIDI note, band-limited per note,
// with a second envelope, an LFO and the mod wheel that can be routed to the table position etc.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "WavetableBank.h"
#include <juce_dsp/juce_dsp.h>

namespace fmws
{
enum ModSource { srcEnv2 = 0, srcLfo, srcModWheel, srcVelocity, numModSources };
enum ModTarget { dstPosition = 0, dstLevel, dstLfoRate, dstPitch, numModTargets };
enum LfoShape  { lfoSine = 0, lfoTriangle, lfoSawUp, lfoSawDown, lfoSquare, lfoSampleHold, numLfoShapes };

inline const char* modSourceName (int s)
{
    static const char* n[] = { "ENV 2", "LFO", "MOD WHEEL", "VELOCITY" };
    return s >= 0 && s < numModSources ? n[s] : "?";
}
inline const char* modTargetName (int t)
{
    static const char* n[] = { "WT POS", "LEVEL", "LFO RATE", "PITCH" };
    return t >= 0 && t < numModTargets ? n[t] : "?";
}
inline const char* lfoShapeName (int s)
{
    static const char* n[] = { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "S&H" };
    return s >= 0 && s < numLfoShapes ? n[s] : "?";
}

inline float lfoValue (int shape, double phase, float sh) // bipolar -1..1
{
    switch (shape)
    {
        case lfoTriangle:   return (float) (1.0 - 4.0 * std::abs (phase - 0.5)) ;
        case lfoSawUp:      return (float) (2.0 * phase - 1.0);
        case lfoSawDown:    return (float) (1.0 - 2.0 * phase);
        case lfoSquare:     return phase < 0.5 ? 1.0f : -1.0f;
        case lfoSampleHold: return sh;
        default:            return (float) std::sin (phase * juce::MathConstants<double>::twoPi);
    }
}

struct ModSlot { int source = -1, target = -1; float amount = 0.0f; bool bipolar = false; };
constexpr int kMaxModSlots = 8;

struct SynthParams
{
    float position = 0.0f;  // 0..1 across the frames
    float attack = 0.005f, decay = 0.3f, sustain = 1.0f, release = 0.15f;
    float env2Attack = 0.5f, env2Decay = 1.0f, env2Sustain = 0.0f, env2Release = 0.5f;
    float lfoHz = 1.0f; int lfoShape = lfoSine; bool lfoRetrig = true;
    float gain = 0.5f;      // linear
    int   voices = 16;
    float glide = 0.0f;     // seconds
    bool  mono = false;
    float modWheel = 0.0f;  // 0..1
    float transpose = 0.0f; // semitones
    std::array<ModSlot, kMaxModSlots> mods {};
};

class WavetableSynth
{
public:
    static constexpr int kMaxVoices = 16;

    // Runs internally at 2x the host rate and filters back down: the band-limited table copies switch per
    // octave, and at 2x the highest harmonic kept is always above 20 kHz, so no note loses its top end
    // and nothing aliases.
    void prepare (double hostRate, int maxBlock = 2048)
    {
        hostSr = hostRate;
        sr = hostRate * 2.0;
        blockMax = juce::jmax (32, maxBlock);
        oversampler = std::make_unique<juce::dsp::Oversampling<float>> (1, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, false);
        oversampler->initProcessing ((size_t) blockMax);
        mono.setSize (1, blockMax);
        for (auto& v : voices) { v.env.setSampleRate (sr); v.env2.setSampleRate (sr); v.active = false; }
        positionSmoothed.reset (sr, 0.03);
        wheelSmoothed.reset (sr, 0.02);
    }

    void setBank (const WavetableBank* b) noexcept { bank = b; }
    void setParams (const SynthParams& p) noexcept { params = p; }

    // UI feedback: modulated position / LFO phase of the most recent voice (-1 = no voice)
    std::atomic<float> displayPosition { -1.0f }, displayLfo { 0.0f }, displayEnv2 { 0.0f }, displayAmp { 0.0f };
    // envelope playhead of the most recent voice, in seconds (-1 = no voice / not released)
    std::atomic<float> displayEnvTime { -1.0f }, displayRelTime { -1.0f };

    void noteOn (int note, float velocity)
    {
        if (params.mono)
        {
            heldNotes.addIfNotAlreadyThere (note);
            auto& v = voices[0];
            const bool legato = v.active && ! v.releasing;
            v.targetFreq = juce::MidiMessage::getMidiNoteInHertz (note);
            if (! legato || params.glide <= 0.0f) v.freq = v.targetFreq;
            v.note = note; v.velocity = velocity;
            if (! legato) startVoice (v);
            lastVoice = &v;
            return;
        }
        Voice* chosen = nullptr;
        const int maxV = juce::jlimit (1, kMaxVoices, params.voices);
        for (int i = 0; i < maxV; ++i)
            if (voices[(size_t) i].active && voices[(size_t) i].note == note) { chosen = &voices[(size_t) i]; break; }
        if (! chosen)
            for (int i = 0; i < maxV; ++i) if (! voices[(size_t) i].active) { chosen = &voices[(size_t) i]; break; }
        if (! chosen)
        {
            chosen = &voices[0];
            for (int i = 1; i < maxV; ++i) if (voices[(size_t) i].age > chosen->age) chosen = &voices[(size_t) i];
        }
        chosen->note = note; chosen->velocity = velocity;
        chosen->freq = chosen->targetFreq = juce::MidiMessage::getMidiNoteInHertz (note);
        startVoice (*chosen);
        lastVoice = chosen;
    }

    void noteOff (int note)
    {
        if (params.mono)
        {
            heldNotes.removeFirstMatchingValue (note);
            auto& v = voices[0];
            if (heldNotes.isEmpty()) { if (v.active) release (v); }
            else if (note == v.note)
            {
                v.note = heldNotes.getLast();
                v.targetFreq = juce::MidiMessage::getMidiNoteInHertz (v.note);
                if (params.glide <= 0) v.freq = v.targetFreq;
            }
            return;
        }
        for (auto& v : voices)
            if (v.active && v.note == note && ! v.releasing) release (v);
    }

    void allNotesOff() { for (auto& v : voices) v.active = false; heldNotes.clear(); displayPosition = -1.0f; displayEnvTime = -1.0f; }

    void render (juce::AudioBuffer<float>& out, int start, int num)
    {
        while (num > 0)
        {
            const int n = juce::jmin (num, blockMax);
            mono.clear (0, 0, n);
            juce::dsp::AudioBlock<float> hostBlock (mono.getArrayOfWritePointers(), 1, (size_t) n);
            auto up = oversampler->processSamplesUp (hostBlock); // gives us the 2x buffer
            up.clear();
            renderInternal (up.getChannelPointer (0), (int) up.getNumSamples());
            oversampler->processSamplesDown (hostBlock);
            for (int ch = 0; ch < juce::jmin (2, out.getNumChannels()); ++ch)
                out.addFrom (ch, start, mono, 0, 0, n);
            start += n; num -= n;
        }
    }

    int getLatencySamples() const { return oversampler ? (int) std::ceil (oversampler->getLatencyInSamples()) : 0; }

private:
    void renderInternal (float* L, int num)
    {
        if (bank == nullptr || bank->levels.empty()) { advanceFreeLfo (num); return; }
        positionSmoothed.setTargetValue (params.position);
        wheelSmoothed.setTargetValue (params.modWheel);
        const juce::ADSR::Parameters ap  { params.attack, params.decay, params.sustain, params.release };
        const juce::ADSR::Parameters ap2 { params.env2Attack, params.env2Decay, params.env2Sustain, params.env2Release };
        const float glideCoef = params.glide > 0 ? (float) std::exp (-1.0 / (params.glide * sr * 0.25)) : 0.0f;
        const float nyq = (float) sr * 0.5f;
        const int lastFrame = bank->numFrames - 1;

        // per-target routing, gathered once per block.
        // Every source is first made unipolar 0..1 (LFO: -1..1 -> 0..1); a bipolar routing maps it to -1..1.
        float amtU[numModTargets][numModSources] {}, amtB[numModTargets][numModSources] {};
        bool anyRate = false;
        for (auto& m : params.mods)
            if (m.source >= 0 && m.source < numModSources && m.target >= 0 && m.target < numModTargets)
            {
                (m.bipolar ? amtB : amtU)[m.target][m.source] += m.amount;
                anyRate |= m.target == dstLfoRate;
            }

        for (auto& v : voices) if (v.active) { v.env.setParameters (ap); v.env2.setParameters (ap2); ++v.age; }


        for (int i = 0; i < num; ++i)
        {
            const float basePos = positionSmoothed.getNextValue();
            const float wheel = wheelSmoothed.getNextValue();
            freePhase += params.lfoHz / sr; if (freePhase >= 1.0) freePhase -= 1.0;
            float s = 0.0f;

            for (auto& v : voices)
            {
                if (! v.active) continue;
                if (glideCoef > 0) v.freq = v.targetFreq + (v.freq - v.targetFreq) * glideCoef;

                const float e2 = v.env2.getNextSample();
                const float lfo = lfoValue (params.lfoShape, v.lfoPhase, v.sh);
                const float src[numModSources] = { e2, 0.5f * (lfo + 1.0f), wheel, v.velocity }; // all 0..1
                auto modFor = [&] (int t) { float m = 0; for (int k = 0; k < numModSources; ++k) m += amtU[t][k] * src[k] + amtB[t][k] * (2.0f * src[k] - 1.0f); return m; };

                // LFO (per voice, so its rate can be modulated per voice)
                double rate = params.lfoHz;
                if (anyRate) rate *= std::pow (2.0, (double) modFor (dstLfoRate) * 4.0);
                v.lfoPhase += rate / sr;
                if (v.lfoPhase >= 1.0) { v.lfoPhase -= 1.0; v.sh = rng.nextFloat() * 2.0f - 1.0f; }

                const float pos01 = juce::jlimit (0.0f, 1.0f, basePos + modFor (dstPosition));
                const float pos = pos01 * (float) lastFrame;
                const int f0 = juce::jlimit (0, lastFrame, (int) pos);
                const int f1 = juce::jmin (lastFrame, f0 + 1);
                const float ff = pos - (float) f0;

                const double pitchMul = std::pow (2.0, (double) modFor (dstPitch) + params.transpose / 12.0); // +/-1 octave per 100%
                const double f = v.freq * pitchMul;
                const float topAllowed = nyq * 0.95f / (float) f;
                int lvl = 0;
                while (lvl < WavetableBank::kLevels - 1 && (float) (1024 >> lvl) > topAllowed) ++lvl;

                const double ph = v.phase * kFrameSize;
                const int idx = (int) ph;
                const float fr = (float) (ph - idx);
                const float* a = bank->level (lvl, f0);
                const float* b = bank->level (lvl, f1);
                const float sa = a[idx] + (a[idx + 1] - a[idx]) * fr;
                const float sb = b[idx] + (b[idx + 1] - b[idx]) * fr;
                const float env = v.env.getNextSample();
                ++v.samplesOn; if (v.releasing) ++v.samplesRel;
                const float levelMod = juce::jlimit (0.0f, 2.0f, 1.0f + modFor (dstLevel));
                s += (sa + (sb - sa) * ff) * env * levelMod * (0.35f + 0.65f * v.velocity);

                v.phase += f / sr;
                if (v.phase >= 1.0) v.phase -= 1.0;
                if (! v.env.isActive()) v.active = false;

                if (&v == lastVoice && i == num - 1)
                {
                    displayPosition = v.active ? pos01 : -1.0f;
                    displayLfo = (float) v.lfoPhase;
                    displayEnv2 = e2;
                    displayAmp = env;
                    displayEnvTime = v.active ? (float) (v.samplesOn / sr) : -1.0f;
                    displayRelTime = v.active && v.releasing ? (float) (v.samplesRel / sr) : -1.0f;
                }
            }
            L[i] += s * params.gain;
        }
        if (lastVoice == nullptr || ! lastVoice->active) { displayPosition = -1.0f; displayLfo = (float) freePhase; displayEnvTime = -1.0f; displayRelTime = -1.0f; }
    }

    struct Voice
    {
        juce::ADSR env, env2;
        double phase = 0, freq = 440, targetFreq = 440, lfoPhase = 0;
        float sh = 0;
        int64_t samplesOn = 0, samplesRel = 0;
        int note = -1; float velocity = 1; bool active = false, releasing = false; uint32_t age = 0;
    };

    void advanceFreeLfo (int num) { freePhase = std::fmod (freePhase + params.lfoHz * num / sr, 1.0); }

    void release (Voice& v) { v.env.noteOff(); v.env2.noteOff(); v.releasing = true; }

    void startVoice (Voice& v)
    {
        v.phase = 0; v.active = true; v.releasing = false; v.age = 0; v.samplesOn = 0; v.samplesRel = 0;
        v.lfoPhase = params.lfoRetrig ? 0.0 : freePhase;
        v.sh = rng.nextFloat() * 2.0f - 1.0f;
        v.env.setParameters ({ params.attack, params.decay, params.sustain, params.release });
        v.env2.setParameters ({ params.env2Attack, params.env2Decay, params.env2Sustain, params.env2Release });
        v.env.reset(); v.env.noteOn();
        v.env2.reset(); v.env2.noteOn();
    }

    std::array<Voice, kMaxVoices> voices;
    juce::Array<int> heldNotes;
    const WavetableBank* bank = nullptr;
    Voice* lastVoice = nullptr;
    SynthParams params;
    double sr = 88200, hostSr = 44100, freePhase = 0;
    int blockMax = 2048;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    juce::AudioBuffer<float> mono;
    juce::Random rng { 0x5eed };
    juce::SmoothedValue<float> positionSmoothed { 0.0f }, wheelSmoothed { 0.0f };
};
} // namespace fmws
