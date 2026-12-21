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
    ~TableRenderer() override { stopThread (4000); }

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

    bool isBusy() const noexcept { return busy.load(); }

    // Keep every published bank alive until the audio thread has moved off it,
    // so a bank is never freed on the audio thread.
    void releaseUnused()
    {
        const juce::ScopedLock sl (keepLock);
        if (keep.size() <= 1) return;
        keep.erase (std::remove_if (keep.begin(), keep.end() - 1,
                                    [] (const BankPtr& p) { return p.use_count() == 1; }),
                    keep.end() - 1);
    }

private:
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
            if (gen == done) { wait (100); continue; }

            busy = true;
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
                bank->generation = gen;
                bank->oversample = os;
                ok = renderTable (r, bank->raw.data(), stale, kNumFrames, os)
                     && bank->build (stale);
                if (ok) publish (bank);
            }
            if (ok) done = gen;
            busy = requested.load() != done;
        }
    }

    void publish (const std::shared_ptr<WavetableBank>& bank)
    {
        BankPtr p = bank;
        { const juce::ScopedLock sl (keepLock); keep.push_back (p); }
        if (onBankReady) onBankReady (p);
        releaseUnused();
    }

    juce::CriticalSection lock, keepLock;
    Recipe pending;
    int pendingOversample = 1;
    std::atomic<uint64_t> requested { 0 };
    uint64_t done = 0;
    std::atomic<bool> busy { false };
    std::vector<BankPtr> keep;
};
} // namespace fmws
