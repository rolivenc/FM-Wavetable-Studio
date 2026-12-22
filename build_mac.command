#!/bin/zsh
# Double-click to build FM Wavetable Studio (Xcode project + VST3 + Standalone + tests),
# install the VST3 and commit to the local git repo. Output also goes to build-log.txt.
cd "$(dirname "$0")"
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
setopt pipefail 2>/dev/null

{
  echo "=== FM Wavetable Studio build $(date) ==="
  JUCE_LOCAL="$HOME/Documents/VSTS Projects/PARTIKL/build-xcode/_deps/juce-src"
  if [ -f "$JUCE_LOCAL/CMakeLists.txt" ]; then JUCE_ARG=(-DJUCE_DIR="$JUCE_LOCAL"); echo "Using JUCE from PARTIKL: $JUCE_LOCAL"; else JUCE_ARG=(); echo "Downloading JUCE 8.0.15"; fi

  cmake -B build-xcode -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64 "${JUCE_ARG[@]}" || { echo "BUILD FAILED (configure)"; exit 1; }
  cmake --build build-xcode --config Release --target FMWavetableStudio_VST3 FMWavetableStudio_Standalone FMWSTests -- -quiet || { echo "BUILD FAILED (compile)"; exit 1; }

  echo "=== Engine tests ==="
  "build-xcode/FMWSTests_artefacts/Release/FMWSTests" || { echo "BUILD FAILED (tests) - nothing installed or committed"; exit 1; }

  echo "=== Install VST3 ==="
  SRC="build-xcode/FMWavetableStudio_artefacts/Release/VST3/FM Wavetable Studio.vst3"
  DEST_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
  mkdir -p "$DEST_DIR"
  # copy as a NEW bundle then swap it in (overwriting in place upsets macOS code signing)
  rm -rf "$DEST_DIR/FM Wavetable Studio.vst3.new"
  cp -R "$SRC" "$DEST_DIR/FM Wavetable Studio.vst3.new"
  rm -rf "$DEST_DIR/FM Wavetable Studio.vst3"
  mv "$DEST_DIR/FM Wavetable Studio.vst3.new" "$DEST_DIR/FM Wavetable Studio.vst3"
  echo "Installed: $DEST_DIR/FM Wavetable Studio.vst3"

  echo "=== Git ==="
  if [ ! -d .git ]; then git init -b main; fi
  git add -A
  if git diff --cached --quiet; then echo "Nothing new to commit"; else git commit -m "${1:-FM Wavetable Studio build}" && echo "Committed"; fi
  git log --oneline | head -3

  echo "BUILD OK"
} 2>&1 | tee build-log.txt
