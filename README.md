# FM Wavetable Studio (by Soundkiller)

A VST3 instrument for building FM wavetables and dropping them straight into Serum 2.
It's a modern rebuild of Jesse Hufstetler's **Serum FM Wavetable Studio**
(Glow Shrimp Software, 2015–2018, https://glowshrimpsoftware.com/sfmwts.html). The table engine
reproduces the original's output **sample for sample**. `tests/` checks this against data
rendered by the original C# code.

## What it does
- **Oscillator stack:** each oscillator phase-modulates the one below it (FM → NEXT OSC), and
  each can also be heard (OUTPUT). Both amounts morph from Start (frame 1) to End (frame 256)
  along one of 10 curves.
- **56 waveshapes** (the original 36 plus 20 Soundkiller shapes) **× level 1 / /10 / /100 / /1k / /10k**, harmonic ×1–256, invert, mute.
- **Play it while you build it:** a polyphonic preview synth (MIDI from your DAW, or the on-screen
  keys). It's band-limited per note, so high notes don't alias. Use WT POS, the ADSR, LEVEL and PITCH
  to audition the table (16 voices).
- **DRAG TO SERUM:** drag the tile onto a Serum 2 oscillator. The WAV is 32-bit float with 2048-sample
  frames and Xfer's `clm` marker, so Serum loads it with no import settings. Click the tile instead
  to save the WAV and show it in Explorer/Finder.
- **Preview modulation:** mod wheel (CC1 or the on-screen wheel), a second envelope (ENV 2), an LFO
  (6 shapes, tempo sync, retrigger) and velocity. Drag a source chip onto WT POS, LEVEL, PITCH or LFO RATE
  (or onto the wave display). The coloured arc on the knob ring is the modulation: drag it up/down to set
  the depth (Shift = fine), double-click it to zero it. Routings are unipolar (upward from the knob) by
  default; switch one to bipolar in its right-click panel.
- **Right-click any knob** to type an exact value and every modulation amount on it.
- Oscillator list: drag rows to reorder, right-click for add above/below, duplicate, copy/paste settings,
  reset, mute/solo, move, delete. Click the blue arrow to mute.
- Shape ◀ ▶ buttons step through the shapes. FM / OUTPUT morph curves: drag the curve up/down to bend it.
- 2D / 3D wave display: drag on it or on the frame bar to scan. A white dot shows where playing notes are.
- Undo/redo, randomize, and recipes saved as `.xml` in the **original app's format** (old recipes
  from `~/Serum Wavetable Recipes` open here, and new ones open in the old app).
- Files go to `Documents/SoundKiller/FM WT Studio/{Wavetables,Recipes}`.
- **Fast:** a typical edit re-renders in about a millisecond. Oscillators are only recomputed when their
  FM input changes, unchanged frames are reused, and morphing tables are split across CPU cores.
  `FMWSTests` prints the timings for your machine.

## Fixes over the original
- A frame where every OUTPUT is at 0 used to produce NaN (a corrupt table). It's now silence.
- **Anti-aliased tables** (MENU > Anti-aliasing: Off by default, choose 4x / 16x / 64x). The original sampled every cycle straight at
  2048 points, so FM sidebands and sharp edges above the frame's Nyquist folded back as inharmonic noise.
  Now each cycle is evaluated at 2048 x oversample points, transformed, and only harmonics 0..1023 are kept,
  with the top ones faded out (Lanczos sigma) so squares and saws stay sharp and flat instead of ringing
  (about 1% edge overshoot instead of the ~18% a hard cutoff gives).
  On an FM-heavy patch that takes the fold-back from about -1 dB (mostly noise) to about -26 dB at 16x and
  about -38 dB at 64x. While you drag a knob you hear/see the instant original-quality table, and the clean one
  replaces it a moment later. Each oscillator is band-limited once when it changes, so recipes with static FM
  stay nearly as fast as before. Exports always wait for the clean table.
  "Off (original app)" gives the old output sample for sample.
- Preview playback is band-limited per note as well.

## Build (Mac)
Double-click `build_mac.command`. It generates `build-xcode/FMWavetableStudio.xcodeproj`, builds the VST3,
the standalone app and the tests, installs the VST3 to `~/Library/Audio/Plug-Ins/VST3`, and commits to the
local git repo. Everything it prints also goes to `build-log.txt`. JUCE 9.0.7 downloads
automatically. To use a local copy (same version), put it in `./JUCE`. To work in Xcode, open
`build-xcode/FMWavetableStudio.xcodeproj` and build the `FMWavetableStudio_VST3` scheme.

## Build (Windows)
1. Install Visual Studio 2022 (Desktop C++) and CMake.
2. In this folder, run:
   ```
   cmake -B build
   cmake --build build --config Release --target FMWavetableStudio_VST3
   ```
   JUCE 9.0.7 downloads automatically. To use a local copy (same version), put it in `./JUCE`.
3. Copy `build/FMWavetableStudio_artefacts/Release/VST3/FM Wavetable Studio.vst3` to
   `C:\Program Files\Common Files\VST3`, or configure with `-DFMWS_COPY_AFTER_BUILD=ON` from an admin shell.

Run the tests with `cmake --build build --config Release --target FMWSTests`, then run `FMWSTests.exe`.

## Release
Pushing to GitHub builds and tests the Windows and macOS VST3 through `.github/workflows/build.yml`. Each run has a
download per platform; inside it is `FM-Wavetable-Studio-<version>-<platform>.zip`, ready to share, with install steps
and licenses. `packaging/package.sh` makes the same zip from a local build.

## License
MIT, see [LICENSE](LICENSE). The FM engine is ported from Jesse Hufstetler's Serum FM Wavetable Studio with permission.
JUCE, the fonts and other libraries have their own licenses, see [packaging/NOTICES.txt](packaging/NOTICES.txt).
Not affiliated with Xfer Records.
