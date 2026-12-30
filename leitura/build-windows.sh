#!/usr/bin/env bash
# Compila o Partitura MIDI para Windows (x64) e gera dist/PartituraMIDI-Windows.zip.
#   sudo apt-get install mingw-w64 zip
set -euo pipefail
cd "$(dirname "$0")"
ENGINE=../app/src/main/cpp
DESK=../desktop
OUT=build-win
P=x86_64-w64-mingw32
rm -rf "$OUT" dist && mkdir -p "$OUT"
FLAGS="-g -O2 -std=c++17 -DNDEBUG -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS"

pids=()
compile() { "$1" $2 -c "$3" -o "$OUT/$(basename "${3%.*}").o" & pids+=($!); }
for f in core/*.cpp src/*.cpp; do compile $P-g++-posix "$FLAGS -Wall" "$f"; done
compile $P-g++-posix "$FLAGS -Wall -Wno-unused-parameter" $DESK/src/PianoHost.cpp
for f in $ENGINE/engine/PianoEngine.cpp $ENGINE/engine/SampleBank.cpp; do compile $P-g++-posix "-g -O3 -std=c++17 -DNDEBUG" "$f"; done
compile $P-gcc-posix "-O3 -w" $ENGINE/third_party/stb_vorbis.c
compile $P-gcc-posix "-O2 -w" $DESK/src/miniaudio_impl.c
for n in imgui imgui_draw imgui_tables imgui_widgets imgui_impl_win32 imgui_impl_dx11; do
  compile $P-g++-posix "$FLAGS -w" $DESK/third_party/imgui/$n.cpp
done
for p in "${pids[@]}"; do wait "$p"; done  # falha se qualquer arquivo falhar
$P-windres -i res/app.rc -o "$OUT/app_res.o" --include-dir res

$P-g++-posix -g -o "$OUT/PartituraMIDI-debug.exe" "$OUT"/*.o -static -static-libgcc -static-libstdc++ -mwindows -municode \
  -ld3d11 -ldxgi -ld3dcompiler -ldwmapi -lwinmm -lole32 -lgdi32 -luuid -lshell32 -limm32

DIST=dist/PartituraMIDI
mkdir -p "$DIST/assets/conteudo"
$P-strip -o "$DIST/PartituraMIDI.exe" "$OUT/PartituraMIDI-debug.exe"
cp -r ../app/src/main/assets/samples ../app/src/main/assets/rhodes "$DIST/assets/"
cp -r assets/fontes "$DIST/assets/"
cp conteudo/modulo*.txt "$DIST/assets/conteudo/"
sed 's/$/\r/' LEIA-ME.txt > "$DIST/LEIA-ME.txt"
(cd dist && zip -qr PartituraMIDI-Windows.zip PartituraMIDI)
ls -la dist/PartituraMIDI-Windows.zip
