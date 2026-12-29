#!/usr/bin/env bash
# Compila, prueba y dibuja la escena de ejemplo.
# Con --rapido, solo compila y crea los cómics de ejemplo: sin pruebas ni imágenes.
# Windows: ejecutar en la terminal UCRT64 de MSYS2. Linux: en cualquier terminal.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ "${MSYSTEM:-}" == UCRT64 ]]; then
  pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,pkgconf,zlib,freetype,libpng,libjpeg-turbo,gtk4}
elif [[ -n "${MSYSTEM:-}" ]]; then
  echo "Abre la terminal UCRT64 (esta es $MSYSTEM)" >&2; exit 1
fi
command -v cmake >/dev/null || { echo "Falta cmake. En Debian/Ubuntu: sudo apt install g++ cmake pkg-config zlib1g-dev libfreetype-dev libpng-dev libjpeg-dev libgtk-4-dev" >&2; exit 1; }
B=${BUILD_DIR:-build}
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release
cmake --build "$B" --parallel
[[ "${1:-}" == --rapido ]] || ctest --test-dir "$B" --output-on-failure
"$B/donart-cli" build examples/jardin.json "$B/jardin.comic"
for c in pelota duelo playa lluvia dragon zombi; do "$B/donart-cli" build "examples/$c.json" "$B/$c.comic"; done
if [[ "${1:-}" != --rapido ]]; then
"$B/donart-cli" export "$B/jardin.comic" "$B/jardin.pdf" --dpi 300
"$B/donart-cli" export "$B/jardin.comic" "$B/jardin-vectorial.pdf" --vector
for s in linea-clara manga noir boceto realista; do
  "$B/donart-cli" render "$B/jardin.comic" "$B/$s.png" --style "$s" --camera 1 --size 1200x800 --dpi 200
done
fi
echo "Listo. Imágenes y PDF en $B/"
if [[ -x "$B/donart-comics-maker" || -x "$B/donart-comics-maker.exe" ]]; then
  echo "Para abrir la ventana: $B/donart-comics-maker $B/duelo.comic"
else
  echo "La ventana no se compiló: falta GTK 4.10 o posterior"
fi
