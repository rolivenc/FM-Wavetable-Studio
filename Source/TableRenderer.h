// Background thread that turns the latest recipe into a WavetableBank.
// A newer request cancels a render in progress, so dragging a knob stays responsive.
#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include "dsp/WavetableBank.h"

namespace fmws
{
class TableRenderer : private juce::Thread
{
public:
    using BankPtr = std::shared_ptr<const WavetableBank>;
    std::function<void (BankPtr)> onBankReady; // called on the render thread

    TableRenderer() : juce::Thread ("FMWS renderer") { startThread (juce::Thread::Priority::low); }
    ~TableRenderer() override { stop(); }

    // After this returns, onBankReady is never called again.
    void stop() { stopThread (4000); }

    // oversample: 1 = the original app's output, >1 = band-limited (see renderTable).
    void request (const Recipe& r, int oversample)
    {
        {
            const juce::ScopedLock sl (lock);
            pending = r;
            pendingOversample = oversample;
            ++requested;
        }
        notify();
    }

    // true from the moment an edit is requested until its finished table is published
    bool isBusy() const noexcept { return requested.load() != done.load(); }

private:
    // Published banks are kept alive here until the audio thread has moved off them, so one is never freed
    // on the audio thread. Returns true while an old bank is still in use.
    bool releaseUnused()
    {
        if (keep.size() > 1)
            keep.erase (std::remove_if (keep.begin(), keep.end() - 1, [] (const BankPtr& p) { return p.use_count() == 1; }), keep.end() - 1);
        return keep.size() > 1;
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            Recipe r; uint64_t gen; int oversample;
            {
                const juce::ScopedLock sl (lock);
                gen = requested;
                r = pending;
                oversample = pendingOversample;
            }
            if (gen == done) { wait (releaseUnused() ? 100 : -1); continue; } // request() wakes it

            auto stale = [&] { return threadShouldExit() || requested.load() != gen; };

            // Pass 1: the fast original-quality table, so dragging a knob answers instantly.
            // Pass 2: the band-limited table at the chosen quality.
            // A newer edit aborts either pass and starts over.
            bool ok = true;
            for (int pass = (oversample > 1 ? 0 : 1); pass < 2 && ok; ++pass)
            {
                const int os = pass == 0 ? 1 : oversample;
                auto bank = std::make_shared<WavetableBank>();
                bank->raw.resize ((size_t) kNumFrames * kFrameSize);
                bank->oversample = os;
                ok = renderTable (r, bank->raw.data(), stale, kNumFrames, os)
                     && bank->build (stale);
                if (ok) publish (bank);
            }
            if (ok) done = gen;
        }
    }

    void publish (const std::shared_ptr<WavetableBank>& bank)
    {
        keep.push_back (bank);
        if (onBankReady) onBankReady (bank);
        releaseUnused();
    }

    juce::CriticalSection lock;
    Recipe pending;
    int pendingOversample = 1;
    std::atomic<uint64_t> requested { 0 }, done { 0 };
    std::vector<BankPtr> keep; // render thread only
};
} // namespace fmws
