#!/bin/bash
# Compila el servidor dedicado (sin gráficos) que usa el entrenamiento de los bots.
# Sirve igual en Linux Mint que en Colab.
#
# uso: bash compilar_servidor.sh [CARPETA_DEL_CODIGO] [CARPETA_DE_COMPILACION]
#   por defecto: ~/armagetronad y ~/build-ded
set -e

SRC=$(realpath "${1:-$HOME/armagetronad}")
BUILD=${2:-$HOME/build-ded}

SUDO=""
if [ "$(id -u)" != 0 ]; then
    SUDO=sudo
fi

echo "== Instalando lo necesario para compilar =="
$SUDO apt-get update -qq
$SUDO apt-get install -y build-essential autoconf automake pkg-config bison \
    libxml2-dev protobuf-compiler libprotobuf-dev libboost-dev libboost-thread-dev

if [ ! -x "$SRC/configure" ]; then
    echo "== Preparando el código (bootstrap) =="
    ( cd "$SRC" && ./bootstrap.sh )
fi

mkdir -p "$BUILD"
cd "$BUILD"
if [ ! -f Makefile ]; then
    echo "== Configurando el servidor dedicado en $BUILD =="
    "$SRC/configure" --enable-dedicated --disable-glout --disable-sysinstall --disable-useradd \
        --disable-games --disable-uninstall --disable-etc --disable-desktop --disable-initscripts
fi

echo "== Compilando (tarda unos minutos la primera vez) =="
make -j"$(nproc)"

echo
echo "Listo: $BUILD/src/armagetronad_main"
