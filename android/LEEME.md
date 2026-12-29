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

- `src/ui/uTouch.cpp`: controles en pantalla (`ENABLE_TOUCH 4`), al estilo de una Nintendo 3DS. Convierte los
  dedos en teclas. En partida: círculo a los lados para girar (un empuje, un giro; hay que regresar
  la mitad para el siguiente). Cuenta lo que se mueve el dedo desde donde se apoya (`TOUCH_TURN_DISTANCE`, en
  el menú "Distancia para girar"), y el centro sigue al dedo si se pasa, para que el regreso sea corto, A frena y B usa el poder del bando.
  Círculo arriba: más velocidad mientras se sostenga; gasta la barra de nitro en unos dos segundos (`CYCLE_BOOST_COST_3D`),
  la misma que usan los poderes. Se puede girar al mismo tiempo. En los menús el círculo mueve la selección, A acepta y B vuelve. No hay botón de cámara: la automática (`CAMERA_AUTO_3D`) ya se encarga.
- `config/sdl2/keys_touch.cfg`: esas teclas. El primer arranque las carga en lugar de `keys_cursor.cfg`,
  que da Espacio (salto) al freno del jugador 2.
- `android/autoexec.cfg`: configuración del celular.
- `android/CMakeLists.txt`: librerías y juego. gl4es traduce OpenGL a OpenGL ES 2; se inicia en
  `sr_InitGL4ES` (`src/render/rScreen.cpp`). Une dibujos seguidos y pierde un `glColor` puesto entre `glEnd` y el
  siguiente `glBegin`: el color va dentro de `glBegin`.
- `StartActivity.java`: lo que abre el icono. Pasa directo al juego, o muestra el informe de error si se cerró solo.
- `GameActivity.java`: copia los datos del APK a la carpeta de la app y arranca el juego.

## Ritmo

- Avisos (`src/tron/gFeel3D.cpp`): cortos, bajo las unidades, con luz del mismo color en la orilla de la pantalla de
  donde viene la noticia. Verde: te salió bien. Celeste: recogiste o usaste algo. Naranja: un rival te sigue. Rojo: peligro, o chocaste.
- Vibración (`HAPTICS_3D`, menú "Vibración"): al girar, derrapar, caer, pisar una placa, chocar y pasar pegado a un muro.
  El juego manda un mensaje de SDL y `GameActivity.onUnhandledMessage` hace vibrar el celular.
- La vista se abre con la velocidad y se cierra un poco al frenar (`CAMERA_RUSH_3D`, menú "Vista de velocidad").
- Rivales que persiguen (`gAIPlayer::Chase3D`, `AI_CHASE_3D`, menú "Rivales te persiguen"): el que ve a un rival a menos de
  45 m, en su piso y sin edificios en medio, lo alcanza, va a su lado de 1 a 3 segundos, lo rebasa y se le cruza. Uno a la vez por moto.
  Mientras tanto va hasta 60 % más rápido que lo normal, igual que el nitro, sin gastarlo. Solo con la IA clásica.
- Rivales con nervios (`gAIPlayer::Mood3D`, `AI_NERVE_3D` 0/1/2, menú "Rivales con nervios"): para que choquen por alguien y no solos.
  Con un enemigo a menos de 22 m (más a menos de 12), o si les cierra el paso, suben los nervios: aro rojo en el piso y chispas.
  Mientras persiguen, se fijan solo en su presa: haz de luz hacia ella. Ante cada muro, según eso, pueden reaccionar tarde; el choque
  cuenta para el enemigo y el aviso dice por qué. Sin nadie a 32 m (`Roam3D`) manejan con calma y no se encierran en su propia estela.
  Medido en 128 rondas de tres bots: choques a más de 30 m de un enemigo, de 64 % a 32 %; cerca o con causa, 71 %.

## Bandos

Antes de una partida local se elige bando en una pantalla dividida en cuatro, cada parte con su moto; se toca la que se quiere (`src/tron/gSide3D.cpp`, `SIDES_3D 1`). El poder gasta nitro; si no
alcanza, B no hace nada.

| Bando | B | Nitro |
|---|---|---|
| Azul | salto | lo que dure en el aire |
| Rojo | bola que rompe el primer muro que encuentra, hasta 150 m | 1 |
| Verde | sus muros crecen 6 s y no se pueden saltar | 2 |
| Naranja | aro que borra el piso donde cae durante 10 s; el que lo lanza también se cae | 1.5 |

En las rampas y en el tazón de la Plaza hay un truco más: con el freno sostenido la moto casi no pierde velocidad,
y al girar derrapa: sale 35 % más rápida y recupera nitro. Sirve hasta 0.7 s después de la subida (`SLOPE_DRIFT_3D`).

Los rivales llevan el color contrario (azul y rojo, verde y naranja). En los tutoriales no hay bandos: B salta.

Los bots de los dos equipos usan su poder (`gSide3D::BotPower`), no antes de 3 s de ronda:

- rojo: si está encerrado, abre el muro de enfrente y sale; o si un rival se esconde detrás de ese muro;
- verde: si un rival va hacia uno de sus muros que solo estorba al crecer (en otro piso, o si el rival vuela);
- naranja: si un rival va a pasar por donde cae el aro, no hay compañeros cerca y tiene espacio para dar la vuelta.

También esquivan hoyos y trampas del piso (`sg_HoleAhead3D` en `src/tron/gAIBase.cpp`). De los aros de sus rivales no
ven todos: entre 45 % y 95 %, según qué tan buenos son.

## Guerra de zonas

`src/tron/gCity3D.cpp`. Nueve zonas, cada una con terreno propio (`src/tron/gCityGen.cpp`: planos dibujados
como texto que la semilla elige, gira y completa con torres), igual durante toda la guerra. Hay tres pisos: calle, techos
y puentes a 3 m y a 6 m, unidos por rampas; a las torres no se sube. Los dos rivales salen a unos 90 m, con una rampa
cerca. Los bots buscan al rival en el piso donde esté y a veces suben por su cuenta (`gAIPlayer::RideCity3D`). 

En el piso hay placas, con su símbolo de luz flotando encima; son iguales para los dos lados y no se gastan:

| Placa | Color | Qué hace |
|---|---|---|
| Turbo | celeste | acelera en el sentido de las flechas |
| Lanzador | amarillo | avienta a un techo; un aro marca dónde se cae |
| Nitro | rosa | llena el nitro y el freno; está en los techos |
| Escudo | blanco | el siguiente muro de luz se rompe en lugar de la moto; no sirve contra edificios |

Los bots las buscan después de los primeros 9 s.

Se reta a una zona vecina y se juega un duelo ahí, a dos
rondas ganadas:

- si ganas, la zona es tuya; si pierdes, el rival se queda con la zona desde la que retaste;
- contra la zona neutral no se pierde nada; la defiende una moto blanca con tu mismo poder;
- después de cada duelo ataca otro bando. Si es a ti, hay que defenderse: al ganar te quedas con la zona de donde vino;
- salir del duelo por el menú no cambia nada.

Cada punto que ganas en un juego local es una unidad (`UNITS_3D`), también si lo gana tu equipo. Se ven arriba, en
lugar de "Tú / Mejor". En el mapa sirven para contratar hasta 3 motociclistas por zona tuya (20, 30 y 40 unidades):

- defienden contigo esa zona, y van contigo cuando retas desde ahí (sale la zona vecina con más gente);
- los rivales tienen de 1 a 4 por zona y suman más con la guerra; el panel dice "Van 2 contra 3";
- si chocas, los tuyos terminan la ronda, al 1.6 de velocidad (más rápido después de 15 s); la cámara pasa a los demás en 1.5 s (`CAMERA_CRASHED_3D`)
  con mapa y marcador; al perder una zona se van los que estaban ahí.

La ciudad la dibuja `src/tron/gCityLook.cpp`: edificios negros con bandas de luz, ventanas y portales, torres con
escalones, puntas o placas, líneas de luz en calles y flechas en las rampas. En
el mapa y el radar las torres van con el color de la zona, y cada piso con el suyo. Las ventanas se prenden y se apagan solas y se iluminan al pasar;
`CITY_LIGHTS_3D 0` (menú "Luces de la ciudad") las deja quietas. Donde alguien chocó quedan manchas, pedazos o la
moto, y se ven en los duelos siguientes de esa zona (`CITY_MARKS_3D`, hasta 16 por zona). Las pantallas dan las
últimas 4 noticias de la guerra (`CITY_NEWS_3D`). Las dos cosas se borran con una guerra nueva.

La vista de fábrica es "Enfoque" (`FOCUS_3D 1`, menú "Vista"): ciudad en gris y cielo liso; el color queda para
motos, rastros, poderes y peligros. Sin letreros ni cuadrícula marcada, con minimapa en gris.
"Completa" (`FOCUS_3D 0`) es la de antes. En PC las dos cuestan lo mismo.

La guerra se guarda sola (`CITY_3D`). `CITY_TERRAIN_3D 0` a `4` arma siempre un terreno, para pruebas.
Probado en PC; en Android todavía no.

## Ayuda al jugador

Solo en juegos locales y solo para la persona, no para los bots: si al chocar hay paso libre a 1.6 m o menos (`ASSIST_SLIP_3D`), se inclina, se hace a un lado y pasa: "¡Por un pelo!".

El ritmo de fábrica es −0.5 (`SP_SPEED_FACTOR`); se pone una sola vez (`SP_PACE_3D`) y se puede cambiar en el menú.

## Probar en un emulador

    ABI=x86_64 android/hacer_apk.sh ~/build-android-pc ~/armagetron3d-x86.apk

Sirve la imagen de Android 7 (`system-images;android-24;default;x86_64`). Sin KVM, el emulador necesita
`ANDROID_I_WANT_MY_TCG=yes` y `-accel off -gpu swiftshader_indirect`, y va a 2 o 3 cuadros por segundo.
Para tocar la pantalla responde mucho antes `adb emu event mouse X Y 0 1` (y `0 0` al soltar) que
`adb shell input`. Lanzar dos `adb` a la vez (por ejemplo, una captura y un toque) puede congelar su controlador gráfico:
el juego se queda parado en `QemuPipeStream::readFully` y hay que reiniciar el emulador.

Conviene probar también con la pantalla en vertical de fábrica (`hw.lcd.width = 720`, `hw.lcd.height = 1280`),
como en un celular: con una horizontal no se nota si el juego pierde la orientación.

La imagen de Android 15 (`system-images;android-35;google_apis;x86_64`) acepta el APK arm64, el mismo que va al
celular. Sin KVM tarda más de cinco minutos en arrancar y el sistema se reinicia a medio camino; se evita con
`adb root` y `adb shell "setprop ro.hw_timeout_multiplier 20; stop; start"` apenas responda `adb`.

## Si el juego falla en un celular

Si el juego se cerró solo, el siguiente arranque muestra un informe con botones para compartirlo o copiarlo.
El mismo informe sale manteniendo pulsado el icono, en "Informe de error" (Android 7.1 o más). Trae el modelo,
la versión de Android, lo que escribió el juego, su registro y, desde Android 11, los últimos cierres.

## Estado (25 de diciembre de 2026)

El APK arm64 se compila, se enlaza y se firma. Es el mismo código que el de x86_64, que se probó en el
emulador:

- instalación, primer arranque, copia de los datos y menús con los botones;
- escribir el nombre con el teclado del celular y cerrar con Intro;
- partida contra un bot: cuenta atrás, giros, radar, medidores, rondas, menú y abandonar la rejilla;
- botón Atrás (abre y cierra el menú) y configuración guardada entre arranques;
- salir a la pantalla de inicio y volver: los gráficos se conservan, el reloj se detiene y el menú sale
  abierto;
- controles de círculo, A y B: menús, giro y poderes. Dos dedos a la vez (A y
  círculo para frenar y girar) solo se comprobaron con dedos simulados en PC: el emulador admite uno;
- elegir bando, el muro y el aro (el salto y la bola se probaron en PC con la misma pantalla);
- salir del juego por el menú y volver a abrirlo;
- pantalla vertical de fábrica: el juego queda en horizontal, también si se interrumpe a media carga;
- informe de error tras un cierre provocado;
- Android 15 con el APK arm64: arranca en horizontal y llega al menú de idiomas (no se jugó una partida).

Sin probar todavía:

- Un celular de verdad: rendimiento, sonido, varios dedos a la vez.

Resuelto en la 0.4: en un Galaxy A54 (Mali, Android 16) el juego se cerraba al arrancar. El chip admite texturas
de 16383, FTGL hacía la de las letras de ese ancho y el driver leía fuera de la memoria. `ftgl_fix.h` la limita a
4096. Reproducido y corregido en PC con ese límite, y confirmado en el celular: la 0.4 ya abre.

Detalles por pulir:

- Los textos del tutorial hablan de teclas ("Press Escape"), y en los menús largos las opciones de abajo
  pasan por detrás del círculo.
- A la fuente le faltan las letras cirílicas (se nota en el nombre del idioma ruso).

Desde la 0.5 el celular no arranca con los ajustes de fábrica del juego, que son arena
plana, sin derrape y bots manejados solo por la red:
- `GameActivity.turnOn3D()` pone una sola vez la arena Procedural y el derrape en los ajustes del jugador, también al
  actualizar. Lo que se elija después en el menú se respeta.
- Los bots usan la IA de siempre. Desde la 0.6 se cambia en Configuración del juego, "IA de los rivales"
  (`AI_BRAIN_3D`): Normal, Mixta (híbrido) o Red entrenada. En una prueba corta (servidor sin pantalla, 2 bots, entre
  6 y 14 minutos de conducción por modo), zigzags por minuto: red sola 82, híbrido con escudo 11, IA de siempre 9.
