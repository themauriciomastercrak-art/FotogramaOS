#!/usr/bin/env bash
# Crea el instalador. Uso: scripts/instalador.sh <carpeta del programa> <Fotograma-Instalar.exe>   (apt install nsis)
set -euo pipefail
S=$(realpath "$1"); O=$(realpath -m "$2"); cd "$(dirname "$0")/../packaging"
V=$(sed -n 's/^project(Fotograma VERSION \([0-9.]*\).*/\1/p' ../CMakeLists.txt); L=$(mktemp); trap 'rm -f "$L"' EXIT
# El desinstalador borra archivo por archivo lo que se instaló, y solo eso.
(cd "$S"; find . -type f | sed 's|^\./||; s|/|\\|g; s|.*|Delete "$INSTDIR\\&"|'; find . -mindepth 1 -depth -type d | sed 's|^\./||; s|/|\\|g; s|.*|RMDir "$INSTDIR\\&"|') > "$L"
LC_ALL=C.UTF-8 makensis -V2 -INPUTCHARSET UTF8 -DORIGEN="$S" -DSALIDA="$O" -DVERSION="$V" -DLISTA="$L" fotograma.nsi
