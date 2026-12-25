# Armagetron 3D para Android

Rama `android`, basada en `fork3d`. El objetivo es un APK (arm64) que funcione sin internet, contra bots.

## Compilar

    android/preparar_entorno.sh          # una vez; la lista de paquetes apt está al inicio del script
    ./bootstrap.sh
    mkdir -p ~/build-android-pc && cd ~/build-android-pc
    ~/armagetronad-android/configure --disable-sysinstall --disable-useradd --disable-initscripts \
        --disable-etc --disable-desktop --disable-uninstall --disable-games
    make -j3
    ~/armagetronad-android/android/hacer_apk.sh ~/build-android-pc ~/armagetron3d.apk

`~/armagetronad-android` es la carpeta de esta rama. La compilación de PC hace falta: la de Android usa
su `aa_config.h`, los archivos de protobuf y la lista de archivos fuente. No se usa Gradle.

`hacer_apk.sh` crea la llave de firma en `~/android-dev`, fuera del repositorio. Un APK firmado con otra
llave no se instala encima del anterior: hay que desinstalar primero, y se pierde el progreso.

## Piezas

- `src/ui/uTouch.cpp`: botones en pantalla (`ENABLE_TOUCH 4`). Convierte los dedos en teclas.
- `config/sdl2/keys_touch.cfg`: esas teclas. El primer arranque las carga en lugar de `keys_cursor.cfg`,
  que da Espacio (salto) al freno del jugador 2.
- `android/autoexec.cfg`: configuración del celular.
- `android/CMakeLists.txt`: librerías y juego. gl4es traduce OpenGL a OpenGL ES 2; se inicia en
  `sr_InitGL4ES` (`src/render/rScreen.cpp`).
- `GameActivity.java`: copia los datos del APK a la carpeta de la app y arranca el juego.

## Estado (25 de diciembre de 2026)

Probado en PC, con dedos simulados y sin pantalla: menús, giros, freno, derrape, salto, cámara, menú a
media partida y dos dedos a la vez.

Primera compilación de Android: CMake configura bien. Se detuvo a mano en el paso 567 de 804, con 0 de los
196 archivos del juego compilados. El único error hasta ahí fue `__FUNC__` en FTGL; el arreglo ya está en
`CMakeLists.txt`, sin volver a compilar. Pueden salir más errores en lo que falta y al enlazar.

Siguiente paso: correr `hacer_apk.sh` (sección Compilar), corregir lo que salga y entregar el APK para
probarlo en un celular.

Sin probar todavía:

- `CMakeLists.txt`, `hacer_apk.sh`, `preparar_entorno.sh` y `GameActivity.java`: escritos, sin una
  compilación de Android completa.
- Los gráficos con gl4es. Puntos a vigilar: `glClipPlane` (radar), `glDrawBuffer`, listas de dibujo y
  los programas ARB de `gCycle.cpp`.
- Pausar y volver a la app, el botón Atrás, el teclado para escribir el nombre y el rendimiento.
- Los textos de ayuda del juego nombran teclas ("Press <Right>") en vez de los botones.
