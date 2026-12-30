#!/usr/bin/env bash
# Testes no Linux: nucleo, conteudo das licoes e a interface inteira com teclado simulado.
# uso: tests/rodar.sh [pasta para as telas em .ppm]
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=${1:-$(mktemp -d)}
B=$(mktemp -d)
trap 'rm -rf "$B"' EXIT
CXX=${CXX:-c++}
pids=()
for f in core/*.cpp src/App.cpp src/ScoreView.cpp tests/*.cpp; do
  $CXX -std=c++17 -O2 -Wall -Wextra -c "$f" -o "$B/$(basename "${f%.cpp}").o" & pids+=($!)
done
for n in imgui imgui_draw imgui_tables imgui_widgets; do
  $CXX -std=c++17 -O1 -w -c ../desktop/third_party/imgui/$n.cpp -o "$B/$n.o" & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
cd "$B"
CORE="Music.o Lessons.o Practice.o"
$CXX core_test.o $CORE -o core_test
$CXX validar.o $CORE -o validar
$CXX ui_test.o App.o ScoreView.o imgui*.o $CORE -o ui_test
cd - >/dev/null
"$B/core_test"
"$B/validar" conteudo/modulo*.txt
"$B/ui_test" assets/fontes "$OUT" conteudo/modulo*.txt
