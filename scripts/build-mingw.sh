#!/usr/bin/env bash
# Compila Fotograma.exe desde Ubuntu 24.04. Antes: scripts/mingw-deps.sh <deps>
# Uso: scripts/build-mingw.sh <deps> <build> <dist>   (MOTOR=<carpeta> evita volver a descargar el motor de voz)
set -euo pipefail
D=$(realpath "$1"); B=$(realpath -m "$2"); DIST=$(realpath -m "$3"); O="$D/out"; T=x86_64-w64-mingw32
cd "$(dirname "$0")/.."
cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$D/toolchain.cmake" \
  -DQT_HOST_PATH=/usr -DQT_HOST_PATH_CMAKE_DIR=/usr/lib/x86_64-linux-gnu/cmake -DCMAKE_PREFIX_PATH="$O/qt" -DFFMPEG_ROOT="$O"
cmake --build "$B"
rm -rf "$DIST"; cmake --install "$B" --prefix "$DIST"
mkdir -p "$DIST/platforms" "$DIST/styles" "$DIST/imageformats"
cp "$O"/qt/bin/Qt6{Core,Gui,Widgets}.dll "$DIST/"
cp "$O/qt/plugins/platforms/qwindows.dll" "$DIST/platforms/"
cp "$O"/qt/plugins/styles/*.dll "$DIST/styles/" 2>/dev/null || true
cp "$O"/qt/plugins/imageformats/{qico,qjpeg}.dll "$DIST/imageformats/" 2>/dev/null || true
G=$(dirname "$($T-g++-posix -print-file-name=libstdc++-6.dll)")
cp "$G"/{libstdc++-6,libgcc_s_seh-1}.dll "$DIST/"
cp "$(find /usr/$T -name libwinpthread-1.dll | head -1)" "$DIST/"
find /usr/$T -name zlib1.dll -exec cp {} "$DIST/" \; 2>/dev/null || true
mkdir -p "$DIST/motor" "$DIST/recursos"
if [ -n "${MOTOR:-}" ]; then cp "$MOTOR"/* "$DIST/motor/"; else scripts/motor.sh win "$DIST/motor"; fi
cp -r recursos/stickers recursos/sonidos "$DIST/recursos/"; rm -f "$DIST/recursos/stickers/emojis.txt"
cp packaging/LEEME.txt "$DIST/"
mkdir -p "$DIST/LICENCIAS"
cp -L /usr/share/common-licenses/{GPL-2,GPL-3,LGPL-3} third_party/nlohmann/LICENSE.txt "$DIST/LICENCIAS/"
for l in sherpa-onnx onnxruntime bzip2; do cp third_party/$l/LICENSE "$DIST/LICENCIAS/$l.txt"; done
mv "$DIST/recursos/stickers/LICENSE-fluentui-emoji.txt" "$DIST/LICENCIAS/fluentui-emoji.txt"
find "$DIST" -path "$DIST/motor" -prune -o \( -name '*.dll' -o -name '*.exe' \) -print | xargs $T-strip -s
# Comprueba que no falte ninguna DLL que no sea del sistema.
for f in $(find "$DIST" -name '*.dll' -o -name '*.exe'); do $T-objdump -p "$f" | sed -n 's/.*DLL Name: //p'; done | sort -u | while read -r d; do
  case $d in api-ms-win-*) continue;; esac       # vienen con Windows 10/11
  [ -e "$DIST/$d" ] || [ -e "$DIST/motor/$d" ] || [ -e "/usr/lib/x86_64-linux-gnu/wine/x86_64-windows/${d,,}" ] || echo "FALTA: $d"; done
echo "Listo: $DIST"
