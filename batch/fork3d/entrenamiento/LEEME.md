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

Se calcula en Python (`recompensa_basica` en `tron3d.py`), así se puede cambiar sin
recompilar el juego. La de ahora es un punto de partida:

- +0.01 por cada paso vivo (unos +0.1 por segundo)
- −1 al morir
- +1 por enemigo eliminado, −1 por compañero eliminado
- +1 si la ronda termina y su equipo es el que quedó vivo
