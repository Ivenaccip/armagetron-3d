# Entrenamiento de los bots (Fase 3)

El servidor dedicado (sin gráficos) tiene un **modo entrenamiento**: abre un socket,
espera a Python y corre con un reloj virtual, al paso de Python y tan rápido como pueda
la computadora. Cada 0.1 s de juego manda lo que ve cada bot que maneja Python (92
números) y lo que pasó; Python contesta con una acción por bot.

| Archivo | Qué es |
|---|---|
| `compilar_servidor.sh` | Compila el servidor dedicado en `~/build-ded` (aparte del juego con gráficos de `~/build-3d`). |
| `tron3d.py` | La conexión: `ServidorTron`, la recompensa por defecto y `TronVecEnv` para Stable-Baselines3. |
| `medir_pasos.py` | Mide cuántos pasos por segundo logra tu máquina. |
| `entrenar.py` | Entrena a los bots con PPO (fase 4); sigue solo si se corta. |
| `evaluar.py` | Pone a jugar versiones guardadas sin aprender y compara cómo juegan. |
| `exportar_cerebro.py` | Convierte un modelo entrenado en el archivo que lee el juego (fase 5). |
| `entrenar_colab.ipynb` | Cuaderno de Colab que compila, entrena y grafica, guardando todo en tu Drive. |

## 1. Compilar el servidor

```
bash ~/armagetronad/batch/fork3d/entrenamiento/compilar_servidor.sh
```

Pide tu contraseña para instalar paquetes. La primera vez tarda unos minutos.

## 2. Medir la velocidad

```
cd ~/armagetronad/batch/fork3d/entrenamiento
python3 medir_pasos.py --build ~/build-ded --src ~/armagetronad
```

Con dos servidores a la vez (uno por núcleo):

```
python3 medir_pasos.py --build ~/build-ded --src ~/armagetronad --servidores 2
```

Solo necesita `numpy`. Si algo falla, el script dice dónde quedó el log del servidor
(`servidor.log` en una carpeta `/tmp/tron3d_...`).

## Cómo están armadas las rondas

- 6 bots, azul contra rojo (3 contra 3). Python maneja 3 (un equipo entero); el otro
  equipo usa la IA de siempre. Con `agentes=6` Python maneja a los dos equipos.
- Arena procedural, nueva cada 10 rondas, con derrape y saltos.
- Una ronda termina para Python cuando muere su último bot, cuando queda un solo
  equipo o a los 120 s de juego (corte por tiempo).

Los ajustes están en `AJUSTES_BASE` dentro de `tron3d.py`.

## La recompensa

Se calcula en Python (en `tron3d.py`), así se puede cambiar sin recompilar el juego. Hay dos
(`--recompensa` en `entrenar.py`):

**combate** (la de los entrenamientos nuevos): premia pelear y ganar la ronda.

- +0.002 por cada paso vivo (unos +0.02 por segundo)
- −1 al morir
- +1.5 por enemigo eliminado, −1.5 por compañero eliminado
- +2 si la ronda termina y su equipo es el que quedó vivo

**basica** (la primera): con ella, sobrevivir era casi toda la recompensa (una vida de 20 s
valía +2) y los bots aprendieron a durar, pero dejaron de eliminar enemigos, que es lo que
gana las rondas.

- +0.01 por cada paso vivo (unos +0.1 por segundo)
- −1 al morir
- +1 por enemigo eliminado, −1 por compañero eliminado
- +1 si la ronda termina y su equipo es el que quedó vivo

## 3. Entrenar (fase 4)

### En Colab

Abre el cuaderno directo desde GitHub:

https://colab.research.google.com/github/Ivenaccip/armagetron-3d/blob/fork3d/batch/fork3d/entrenamiento/entrenar_colab.ipynb

Usa un entorno de CPU y corre las celdas en orden. Todo queda en tu Drive, en `tron3d/`:
el servidor ya compilado (para no compilarlo en cada sesión) y cada entrenamiento en
`tron3d/entrenamientos/NOMBRE/`. Si la sesión se corta, vuelve a correr todo y el
entrenamiento sigue desde el último punto guardado.

### En tu máquina

Necesita `stable-baselines3` (que instala PyTorch):

```
cd ~/armagetronad/batch/fork3d/entrenamiento
python3 entrenar.py --build ~/build-ded --src ~/armagetronad --carpeta ~/tron3d/prueba1 --pasos 2000000
```

### Qué queda en la carpeta

| Archivo | Qué es |
|---|---|
| `ultimo.zip` | El modelo completo, para seguir entrenando. |
| `politica.npz` | Solo la red que decide (92 → 128 → 128 → 7, tanh), para el juego en la fase 5. |
| `progreso.csv` | Una fila por tanda de aprendizaje. |
| `ajustes.json` | Con qué ajustes se entrenó. |
| `copias/` | Una copia del modelo cada millón de pasos. |
| `mejor.zip`, `mejor_politica.npz` | La versión que más rondas ganó (promedio de las últimas 50 tandas, unos 300,000 pasos). |
| `mejor.json` | En qué paso fue la mejor versión y cómo jugaba. |
| `detalle.csv` | Cada 10 tandas, cómo juega: de qué mueren sus motos y los rivales, cómo terminan las rondas, acciones, velocidad y pisos. |

La tasa de aprendizaje baja en línea recta hasta 0 al llegar a la meta (`--pasos`): al
principio el bot cambia rápido y al final solo afina. Si después subes la meta, la tasa
vuelve a subir un poco (es la proporción que falta para la nueva meta).

### Cómo leer el progreso

Un **paso** es una decisión de una moto (cada 0.1 s de juego). Las motos muertas siguen
contando pasos hasta que termina la ronda, así que hay más pasos que experiencias.

- **vida media:** cuántos segundos dura viva una moto. Es lo primero que debe subir.
- **kills/vida:** enemigos que elimina cada moto antes de morir.
- **rondas ganadas:** rondas en que el equipo de Python es el que queda vivo.
- **entropía:** qué tan al azar elige. Con 7 acciones, 1.95 es totalmente al azar; baja
  a medida que el bot se decide. Si baja muy rápido y la vida media no sube, se atoró.

### Comparar versiones

```
python3 evaluar.py --build ~/build-ded --src ~/armagetronad --rondas 500 \
    --modelo ~/tron3d/combate1/mejor.zip --modelo ~/tron3d/combate1/ultimo.zip
```

Cada versión juega 500 rondas contra la IA normal sin aprender, y se imprime una tabla lado
a lado. En Colab es la sección 8 del cuaderno; el resultado queda en `tron3d/evaluaciones/`.

## 4. Llevar el bot al juego (fase 5)

El juego trae la red en `bots/bot3d.bin` y con `AI_BRAIN_3D 1` (lo normal) los bots la usan en
lugar de la IA de siempre. Para poner otra versión:

```
python3 exportar_cerebro.py ~/tron3d/combate3/mejor.zip --salida ~/.armagetronad/var/bots/bot3d.bin
```

La de `~/.armagetronad/var/bots/` tiene prioridad sobre la que trae el juego. Ajustes en la
consola del juego:

| Ajuste | Qué hace |
|---|---|
| `AI_BRAIN_3D 0` / `1` / `2` | La IA de siempre / la red entrenada / híbrido: la IA de siempre, y la red toma el control en los aprietos. |
| `AI_BRAIN_TEMPERATURE_3D` | 1 juega como entrenó; más alta, más descuidado; 0, siempre la mejor acción. |
| `AI_BRAIN_ERROR_3D` | Probabilidad de una acción al azar en cada decisión (0.01 = 1 %). |
| `AI_BRAIN_TRIGGER_3D` | Híbrido: la red entra cuando la pared de enfrente o el enemigo más cercano (en el mismo piso) están a menos de estos segundos. 1 por defecto (unas 20 unidades a velocidad normal); 0, nunca. |
| `AI_BRAIN_HOLD_3D` | Híbrido: segundos que la red se queda con el control después del peligro (1 por defecto). Sale cuando todo está a más del doble del disparador. |
| `AI_BRAIN_SHIELD_3D` | Escudo: la red no puede girar, seguir ni frenar hacia una pared a menos de estos segundos. 0 = apagado (como entrenó); prueba 0.2. En un callejón sin salida no actúa. |
| `AI_BRAIN_FILE_3D` | Otro archivo de red. |

El híbrido y el escudo no se pueden medir con `evaluar.py` (ese evalúa la política en Python);
se prueban jugando.

En el entrenamiento los rivales siempre usan la IA de siempre (`AI_BRAIN_3D 0` en los ajustes
del servidor).
