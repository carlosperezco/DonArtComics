#!/usr/bin/env bash
# Crea el instalador de Windows en dist/. Se ejecuta en la terminal UCRT64 de MSYS2.
#   bash scripts/instalador-windows.sh                 (con --sin-pruebas no repite las pruebas)
# Reúne el programa, la biblioteca y las DLL que necesita: quien lo instale no necesita MSYS2.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ "${MSYSTEM:-}" == UCRT64 ]] || { echo "Abre la terminal UCRT64 de MSYS2" >&2; exit 1; }
P=mingw-w64-ucrt-x86_64
pacman -S --needed "$P"-{gcc,cmake,ninja,pkgconf,zlib,freetype,libpng,libjpeg-turbo,gtk4,nsis}
VERSION=$(sed -nE 's/^project\(donart-comics-maker VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
B=build-instalador D=dist/programa U=/ucrt64
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release
cmake --build "$B" --parallel
[[ "${1:-}" == --sin-pruebas ]] || ctest --test-dir "$B" --output-on-failure
rm -rf dist/programa; mkdir -p "$D"
cp "$B"/donart-comics-maker.exe "$B"/donart-cli.exe "$D"/
strip "$D"/*.exe
cp -r library LICENSE THIRD_PARTY.md "$D"/

# Módulos que GTK carga al arrancar (imágenes), sus ajustes, sus textos traducidos y los iconos de los botones.
if [[ -d $U/lib/gdk-pixbuf-2.0 ]]; then
  mkdir -p "$D/lib"; cp -r $U/lib/gdk-pixbuf-2.0 "$D/lib/"; find "$D/lib" -name '*.a' -delete
fi
mkdir -p "$D/share/glib-2.0/schemas" "$D/share/icons"
cp $U/share/glib-2.0/schemas/org.gtk.gtk4.*.xml "$D/share/glib-2.0/schemas/"
glib-compile-schemas "$D/share/glib-2.0/schemas"
for l in es it fr pt; do
  for m in gtk40 glib20; do
    if [[ -f $U/share/locale/$l/LC_MESSAGES/$m.mo ]]; then mkdir -p "$D/share/locale/$l/LC_MESSAGES"; cp "$U/share/locale/$l/LC_MESSAGES/$m.mo" "$D/share/locale/$l/LC_MESSAGES/"; fi
  done
done
for i in hicolor/index.theme Adwaita/index.theme Adwaita/symbolic Adwaita/scalable; do
  if [[ -e $U/share/icons/$i ]]; then mkdir -p "$D/share/icons/$(dirname $i)"; cp -r "$U/share/icons/$i" "$D/share/icons/$i"; fi
done

# Las DLL: las que usa el programa y las que usan esos módulos.
# Se leen con objdump, que viene con el compilador: ldd no está en todas las instalaciones de MSYS2.
declare -A visto=()
pendientes=("$D"/*.exe)
if [[ -d $D/lib ]]; then while IFS= read -r f; do pendientes+=("$f"); done < <(find "$D/lib" -name '*.dll'); fi
: > dist/dll.txt
while ((${#pendientes[@]})); do
  f=${pendientes[0]}; pendientes=("${pendientes[@]:1}")
  while IFS= read -r n; do
    n=${n%$'\r'}
    [[ -z ${visto[${n,,}]:-} ]] || continue
    visto[${n,,}]=1
    if [[ -f $U/bin/$n ]]; then echo "$U/bin/$n" >> dist/dll.txt; pendientes+=("$U/bin/$n"); fi      # las demás son de Windows
  done < <(objdump -p "$f" | sed -n 's/^.*DLL Name: //p')
done
sort -u -o dist/dll.txt dist/dll.txt
[[ -s dist/dll.txt ]] || { echo "No se ha encontrado ninguna DLL: ¿se ha compilado con UCRT64?" >&2; exit 1; }
xargs -d '\n' cp -t "$D" < dist/dll.txt
# Las licencias de esas bibliotecas van con ellas.
mkdir -p "$D/share/licenses"
xargs -d '\n' pacman -Qqo < dist/dll.txt | sort -u | while read -r q; do
  n=${q#"$P"-}
  if [[ -d $U/share/licenses/$n ]]; then cp -r "$U/share/licenses/$n" "$D/share/licenses/"; else echo "aviso: $q no trae archivo de licencia"; fi
done
pacman -Q $(xargs -d '\n' pacman -Qqo < dist/dll.txt | sort -u) > "$D/share/licenses/versiones.txt"

# ¿Arranca sin MSYS2? La consola usa la misma biblioteca de dibujo que la ventana.
(cd "$D" && PATH=/c/Windows/System32 ./donart-cli.exe build ../../examples/jardin.json ../prueba.comic) || { echo "El programa no funciona fuera de MSYS2: falta alguna DLL" >&2; exit 1; }
rm -f dist/prueba.comic
makensis -V2 -DVERSION="$VERSION" "-DORIGEN=$(cygpath -w "$PWD/$D")" "-DSALIDA=$(cygpath -w "$PWD/dist/DonArt-Comics-Maker-$VERSION-instalador.exe")" "-DICONO=$(cygpath -w "$PWD/ui-gtk/donart-comics-maker.ico")" packaging/windows/instalador.nsi
(cd dist && sha256sum DonArt-Comics-Maker-"$VERSION"-instalador.exe | tee DonArt-Comics-Maker-"$VERSION"-instalador.exe.sha256)
echo "Listo: dist/DonArt-Comics-Maker-$VERSION-instalador.exe"
