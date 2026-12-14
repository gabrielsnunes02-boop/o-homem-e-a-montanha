#!/usr/bin/env bash
# Compila o Piano MIDI para Windows (x64) com MinGW-w64 e gera
# dist/PianoMIDI-Windows.zip (PianoMIDI.exe + pasta assets).
#
#   sudo apt-get install mingw-w64 zip
#   ./desktop/build-windows.sh
set -euo pipefail
cd "$(dirname "$0")"
ROOT=..
ENGINE=$ROOT/app/src/main/cpp
CXX=x86_64-w64-mingw32-g++-posix
CC=x86_64-w64-mingw32-gcc-posix
WINDRES=x86_64-w64-mingw32-windres
OUT=build-win
mkdir -p "$OUT"

CXXFLAGS="-g -O2 -std=c++17 -DNDEBUG -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -Wall -Wno-unused-parameter"
ENGINEFLAGS="-g -O3 -std=c++17 -DNDEBUG -Wall"

objs=()
compile() {  # compile <compilador> <flags> <fonte>; sempre recompila (os headers mudam junto)
  local obj="$OUT/$(basename "${3%.*}").o"
  $1 $2 -c "$3" -o "$obj"
  objs+=( "$obj" )
}

compile "$CXX" "$ENGINEFLAGS" "$ENGINE/engine/PianoEngine.cpp"
compile "$CXX" "$ENGINEFLAGS" "$ENGINE/engine/SampleBank.cpp"
compile "$CC" "-O3 -w" "$ENGINE/third_party/stb_vorbis.c"
compile "$CC" "-O2 -w" "src/miniaudio_impl.c"
compile "$CXX" "$CXXFLAGS" "src/PianoHost.cpp"
compile "$CXX" "$CXXFLAGS" "src/Settings.cpp"
compile "$CXX" "$CXXFLAGS" "src/Widgets.cpp"
compile "$CXX" "$CXXFLAGS" "src/main.cpp"
for f in third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp \
         third_party/imgui/imgui_widgets.cpp third_party/imgui/imgui_impl_win32.cpp third_party/imgui/imgui_impl_dx11.cpp; do
  compile "$CXX" "-O2 -std=c++17 -DUNICODE -D_UNICODE -w" "$f"
done
$WINDRES -i res/app.rc -o "$OUT/app_res.o" --include-dir res
objs+=( "$OUT/app_res.o" )

$CXX -g -o "$OUT/PianoMIDI.exe" "${objs[@]}" -static -static-libgcc -static-libstdc++ -mwindows -municode \
  -ld3d11 -ldxgi -ld3dcompiler -ldwmapi -lwinmm -lole32 -lgdi32 -luuid -lshell32 -limm32
# Copia com simbolos (para traduzir enderecos de crash com addr2line) e versao enxuta.
cp "$OUT/PianoMIDI.exe" "$OUT/PianoMIDI-debug.exe"
x86_64-w64-mingw32-strip "$OUT/PianoMIDI.exe"

# Pacote: exe + assets + leia-me.
DIST=dist/PianoMIDI
rm -rf dist && mkdir -p "$DIST/assets"
cp "$OUT/PianoMIDI.exe" "$DIST/"
cp -r "$ROOT/app/src/main/assets/samples" "$ROOT/app/src/main/assets/rhodes" "$ROOT/app/src/main/assets/piano_full" "$DIST/assets/"
cp -r pads "$DIST/assets/pads"
cp LEIA-ME.txt "$DIST/"
(cd dist && zip -qr PianoMIDI-Windows.zip PianoMIDI)
ls -la dist/PianoMIDI-Windows.zip "$DIST/PianoMIDI.exe"
