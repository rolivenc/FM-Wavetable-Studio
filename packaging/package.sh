#!/bin/bash
# Makes the zip people download: the VST3, install steps and licenses.
#   packaging/package.sh <cmake build folder> <macOS|Windows>     -> dist/FM-Wavetable-Studio-<version>-<platform>.zip
set -euo pipefail
cd "$(dirname "$0")/.."
BUILD="$1"; PLATFORM="$2"
VERSION=$(sed -n 's/^project (FMWavetableStudio VERSION \([0-9.]*\)).*/\1/p' CMakeLists.txt)
JUCE=$(sed -n 's/^JUCE_SOURCE_DIR:STATIC=//p' "$BUILD/CMakeCache.txt" | tr -d '\r')
[ -n "$VERSION" ] && [ -n "$JUCE" ] || { echo "Can't read the version or the JUCE folder"; exit 1; }

NAME="FM-Wavetable-Studio-$VERSION-$PLATFORM"
OUT="dist/$NAME"
rm -rf "$OUT" "$OUT.zip"
mkdir -p "$OUT"

PLUGIN="$OUT/FM Wavetable Studio.vst3"
cp -R "$BUILD/FMWavetableStudio_artefacts/Release/VST3/FM Wavetable Studio.vst3" "$PLUGIN"
if [ "$PLATFORM" = macOS ]; then
  codesign --force --sign - "$PLUGIN" # free "ad-hoc" signature: Apple Silicon refuses to load unsigned code
  codesign --verify --strict "$PLUGIN"
fi

cp "packaging/INSTALL-$PLATFORM.txt" "$OUT/INSTALL.txt"
cp LICENSE "$OUT/LICENSE.txt"

# The notices, then the full license text of each library JUCE builds into the plug-in.
# A missing file stops the build, so a JUCE update can't silently drop one.
{
  cat packaging/NOTICES.txt
  while IFS='|' read -r lib file; do
    printf '\n\n%s\n%s\n%s\n\n' "----------------------------------------------------------------" "$lib" "----------------------------------------------------------------"
    cat "$file"
  done <<LIST
SIL Open Font License 1.1 (Barlow Semi Condensed, Nunito)|assets/fonts/OFL.txt
VST3 SDK|$JUCE/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt
zlib|$JUCE/modules/juce_core/zip/zlib/LICENSE
libpng|$JUCE/modules/juce_graphics/image_formats/pnglib/LICENSE
Independent JPEG Group library|$JUCE/modules/juce_graphics/image_formats/jpglib/README
libwebp|$JUCE/modules/juce_graphics/image_formats/libwebp/COPYING
HarfBuzz|$JUCE/modules/juce_graphics/fonts/harfbuzz/COPYING
SheenBidi|$JUCE/modules/juce_graphics/unicode/sheenbidi/LICENSE
LunaSVG|$JUCE/modules/juce_graphics/drawables/lunasvg/LICENSE
PlutoVG|$JUCE/modules/juce_graphics/drawables/lunasvg/plutovg/LICENSE
FLAC|$JUCE/modules/juce_audio_formats/codecs/flac/Flac Licence.txt
libogg|$JUCE/modules/juce_audio_formats/codecs/ogg/COPYING
libvorbis|$JUCE/modules/juce_audio_formats/codecs/vorbis/COPYING
Opus|$JUCE/modules/juce_audio_formats/codecs/opus/opus/COPYING
opusfile|$JUCE/modules/juce_audio_formats/codecs/opus/opusfile/COPYING
libopusenc|$JUCE/modules/juce_audio_formats/codecs/opus/libopusenc/COPYING
LIST
} > "$OUT/THIRD-PARTY-NOTICES.txt"

# CMake's zip works the same on both systems and keeps the Mac plug-in's executable permission
(cd dist && cmake -E tar cf "$NAME.zip" --format=zip "$NAME")
echo "Made $OUT.zip"
