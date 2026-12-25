#!/bin/sh
# Junta los datos del juego en una carpeta, para el APK.
# Uso: preparar_datos.sh CARPETA_COMPILADA DESTINO   (DESTINO no debe existir)
set -e
src=$(cd "$(dirname "$0")/.." && pwd)
build=$(cd "$1" && pwd)
dest=$2
[ ! -e "$dest" ] || { echo "$dest ya existe" >&2; exit 1; }
mkdir -p "$dest"
for d in language config textures models sound music bots resource; do
    for from in "$src" "$build"; do
        [ ! -d "$from/$d" ] || cp -RL "$from/$d" "$dest/"
    done
done
find "$dest" \( -name 'Makefile*' -o -name 'AGENTS.md' -o -name '*.in' -o -name '*.py' \) -type f -exec rm -f {} +
cp "$src/android/autoexec.cfg" "$dest/config/"
cp "$src/COPYING.txt" "$dest/"
