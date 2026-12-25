#!/bin/bash
# Compila el juego para Android y arma el APK firmado.
# Uso: hacer_apk.sh CARPETA_COMPILADA_EN_PC SALIDA.apk
# Variables: ANDROID_DEV (por defecto ~/android-dev; adentro: jdk, sdk, src)
#   ABI (por defecto arm64-v8a; x86_64 sirve para el emulador)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
pc=$(cd "$1" && pwd)
out=$(realpath -m "$2")
dev=${ANDROID_DEV:-$HOME/android-dev}
sdk=$dev/sdk
tools=$sdk/build-tools/35.0.0
platform=$sdk/platforms/android-35/android.jar
ndk=$(ls -d "$sdk"/ndk/* | sort -V | tail -1)
cmake=$(ls -d "$sdk"/cmake/*/bin | sort -V | tail -1)
export JAVA_HOME=$dev/jdk PATH=$dev/jdk/bin:$PATH
work=$dev/build
key=$dev/armagetron3d.keystore     # sin esta llave no se pueden instalar actualizaciones encima
abi=${ABI:-arm64-v8a}
mkdir -p "$work"

"$cmake/cmake" -S "$here" -B "$work/$abi" -G Ninja -DCMAKE_MAKE_PROGRAM="$cmake/ninja" \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=$abi -DANDROID_PLATFORM=android-24 -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release -DDEPS="$dev/src" -DPC="$pc"
nice "$cmake/ninja" -C "$work/$abi" -j"${JOBS:-3}" main

stage=$(mktemp -d "$work/apk.XXXXXX")
mkdir -p "$stage/lib/$abi" "$stage/assets" "$stage/res/mipmap-xxhdpi" "$stage/gen" "$stage/classes"
for lib in main SDL2; do
    find "$work/$abi" -name "lib$lib.so" -exec cp {} "$stage/lib/$abi/" \;
done
"$ndk"/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip "$stage/lib/$abi/"*.so
"$here/preparar_datos.sh" "$pc" "$stage/assets/data"
cp -r "$here/app/src/main/res/." "$stage/res/"
cp "$here/../desktop/icons/128x128/armagetronad.png" "$stage/res/mipmap-xxhdpi/ic_launcher.png"

"$tools/aapt2" compile --dir "$stage/res" -o "$stage/res.zip"
sed 's/<manifest /<manifest package="io.github.ivenaccip.armagetron3d" /' "$here/app/src/main/AndroidManifest.xml" > "$stage/AndroidManifest.xml"
"$tools/aapt2" link -o "$stage/base.apk" -I "$platform" --manifest "$stage/AndroidManifest.xml" \
    --min-sdk-version 24 --target-sdk-version 35 --java "$stage/gen" -A "$stage/assets" "$stage/res.zip"
find "$here/app/src/main/java" "$dev/src/SDL2/android-project/app/src/main/java" "$stage/gen" -name '*.java' > "$stage/java.txt"
javac -nowarn -source 8 -target 8 -bootclasspath "$platform:$tools/core-lambda-stubs.jar" -d "$stage/classes" @"$stage/java.txt"
find "$stage/classes" -name '*.class' > "$stage/classes.txt"
"$tools/d8" --release --min-api 24 --lib "$platform" --output "$stage" @"$stage/classes.txt"
(cd "$stage" && python3 -m zipfile -l base.apk > /dev/null && jar uf0 base.apk classes.dex lib)

if [ ! -e "$key" ]; then
    (umask 077; head -c 24 /dev/urandom | base64 > "$key.clave")
    keytool -genkeypair -keystore "$key" -storepass:file "$key.clave" -alias juego -keyalg RSA -keysize 2048 \
        -validity 10000 -dname "CN=Armagetron 3D"
fi
mkdir -p "$(dirname "$out")"
"$tools/zipalign" -f -P 16 4 "$stage/base.apk" "$stage/aligned.apk"
"$tools/apksigner" sign --ks "$key" --ks-pass file:"$key.clave" --out "$out" "$stage/aligned.apk"
"$tools/apksigner" verify "$out"
ls -la "$out"
