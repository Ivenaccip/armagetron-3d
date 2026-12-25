#!/bin/bash
# Baja lo necesario para compilar el APK en un Linux x86_64 (~4 GB):
# Java, el SDK y el NDK de Android y el código de las librerías.
# Al instalar el SDK se aceptan sus licencias: https://developer.android.com/studio/terms
# Uso: preparar_entorno.sh      (carpeta: $ANDROID_DEV, por defecto ~/android-dev)
#
# Paquetes de Ubuntu/Debian para la compilación de PC, que genera archivos que usa la de Android
# (protoc tiene que ser 3.21.12, igual que la librería de abajo):
#   sudo apt install build-essential autoconf automake pkg-config bison protobuf-compiler \
#     libprotobuf-dev libsdl2-dev libsdl2-image-dev libsdl2-mixer-dev libglew-dev libglu1-mesa-dev \
#     libftgl-dev libxml2-dev libpng-dev libboost-thread-dev libboost-system-dev python3 curl git unzip
set -euo pipefail
dev=${ANDROID_DEV:-$HOME/android-dev}
mkdir -p "$dev/src" "$dev/dl"
cd "$dev"

if [ ! -x jdk/bin/javac ]; then
    curl -fsSL -o dl/jdk.tgz https://api.adoptium.net/v3/binary/latest/17/ga/linux/x64/jdk/hotspot/normal/eclipse
    mkdir -p jdk && tar xzf dl/jdk.tgz -C jdk --strip-components=1
fi
export JAVA_HOME=$dev/jdk PATH=$dev/jdk/bin:$PATH

if [ ! -d sdk/cmdline-tools/latest ]; then
    curl -fsSL -o dl/clt.zip https://dl.google.com/android/repository/commandlinetools-linux-17093898_latest.zip
    mkdir -p sdk/cmdline-tools
    unzip -q dl/clt.zip -d sdk/cmdline-tools
    mv sdk/cmdline-tools/cmdline-tools sdk/cmdline-tools/latest
fi
# "yes" termina con SIGPIPE; con pipefail eso contaría como error
set +o pipefail
yes | sdk/cmdline-tools/latest/bin/sdkmanager platforms/android-35 build-tools/35.0.0 platform-tools \
    ndk/27.3.13750724 cmake/3.31.6
set -o pipefail

# nombre, repositorio de GitHub, etiqueta o commit
while read -r name repo ref; do
    [ ! -e "src/$name/.listo" ] || continue
    [ -d "src/$name/.git" ] || git init -q "src/$name"
    git -C "src/$name" fetch -q --depth 1 "https://github.com/$repo" "$ref"
    git -C "src/$name" checkout -q FETCH_HEAD
    touch "src/$name/.listo"
    echo "$name listo"
done <<LISTA
SDL2 libsdl-org/SDL release-2.30.9
SDL2_image libsdl-org/SDL_image release-2.8.2
SDL2_mixer libsdl-org/SDL_mixer release-2.8.0
freetype freetype/freetype VER-2-13-3
libxml2 GNOME/libxml2 v2.9.14
protobuf protocolbuffers/protobuf v21.12
gl4es ptitSeb/gl4es afa2a3466a91b6e84c284e95e7586107c4cbd869
GLU ptitSeb/GLU 2fed2bda2b725d2b9e32c435b48d5141cc95827f
ftgl frankheckenbach/ftgl 4773da13ee54427a96dabe46e088519d3f8785f6
LISTA
