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

    void request (const Recipe& r)
    {
        {
            const juce::ScopedLock sl (lock);
            pending = r;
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
            Recipe r; uint64_t gen;
            {
                const juce::ScopedLock sl (lock);
                gen = requested;
                r = pending;
            }
            if (gen == done) { wait (100); continue; }

            busy = true;
            auto stale = [&] { return threadShouldExit() || requested.load() != gen; };
            auto bank = std::make_shared<WavetableBank>();
            bank->raw.resize ((size_t) kNumFrames * kFrameSize);
            bank->generation = gen;
            if (renderTable (r, bank->raw.data(), stale) && bank->build (stale))
            {
                done = gen;
                BankPtr p = bank;
                { const juce::ScopedLock sl (keepLock); keep.push_back (p); }
                if (onBankReady) onBankReady (p);
                releaseUnused();
            }
            busy = requested.load() != done;
        }
    }

    juce::CriticalSection lock, keepLock;
    Recipe pending;
    std::atomic<uint64_t> requested { 0 };
    uint64_t done = 0;
    std::atomic<bool> busy { false };
    std::vector<BankPtr> keep;
};
} // namespace fmws
