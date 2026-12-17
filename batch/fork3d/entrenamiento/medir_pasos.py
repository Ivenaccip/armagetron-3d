"""Mide cuántos pasos por segundo logra el servidor en modo entrenamiento.

Arranca uno o varios servidores, maneja sus bots con acciones al azar y cuenta:
pasos de decisión por segundo, experiencias por segundo (pasos x bots), qué tan rápido
corre el juego comparado con el tiempo real, y cuánto tardaría juntar 1 millón de
experiencias.

uso:
    python3 medir_pasos.py --build ~/build-ded --src ~/armagetronad
    python3 medir_pasos.py --build ~/build-ded --src ~/armagetronad --servidores 2 --pasos 3000
"""

import argparse
import time

import numpy as np

from tron3d import ACCIONES, RAZONES, ServidorTron


def main():
    p = argparse.ArgumentParser(description="Velocidad del servidor de entrenamiento")
    p.add_argument("--build", default="~/build-ded", help="carpeta de compilación del servidor dedicado")
    p.add_argument("--src", default="~/armagetronad", help="carpeta del código")
    p.add_argument("--agentes", type=int, default=3, help="bots que maneja Python en cada servidor")
    p.add_argument("--servidores", type=int, default=1, help="servidores al mismo tiempo")
    p.add_argument("--pasos", type=int, default=2000, help="pasos de decisión por servidor")
    args = p.parse_args()

    # acciones al azar, casi siempre seguir derecho (como manejaría alguien)
    probabilidades = np.array([0.70, 0.10, 0.10, 0.03, 0.03, 0.02, 0.02])
    azar = np.random.default_rng(0)

    print(f"Arrancando {args.servidores} servidor(es) con {args.agentes} bots de Python cada uno...")
    servidores = [ServidorTron(args.build, args.src, agentes=args.agentes) for _ in range(args.servidores)]
    try:
        estados = [s.recibir() for s in servidores]
        for i, e in enumerate(estados):
            print(f"Servidor {i + 1}: equipos de los bots de Python {e.equipo.tolist()} (-1 = lugar vacío)")
        print("Conectado. Midiendo...\n")

        pasos = experiencias = 0
        tiempo_juego = 0.0
        rondas, duraciones, razones = 0, [], {}
        muertes = kills = 0
        entre_rondas = 0.0
        inicio = time.perf_counter()
        for _ in range(args.pasos):
            t0 = time.perf_counter()
            cambio_de_ronda = any(e.terminada for e in estados)
            for s, e in zip(servidores, estados):
                if e.terminada:
                    s.enviar(np.zeros(args.agentes, dtype=np.uint8))
                else:
                    s.enviar(azar.choice(len(ACCIONES), size=args.agentes, p=probabilidades))
            for i, s in enumerate(servidores):
                antes = estados[i]
                e = s.recibir()
                if not antes.terminada:
                    pasos += 1
                    experiencias += int(antes.vivo.sum())
                    if e.ronda == antes.ronda:
                        tiempo_juego += max(0.0, e.tiempo - antes.tiempo)
                    muertes += int(e.murio.sum())
                    kills += int(e.kills.sum())
                if e.terminada:
                    rondas += 1
                    duraciones.append(e.tiempo)
                    razones[e.razon] = razones.get(e.razon, 0) + 1
                estados[i] = e
            if cambio_de_ronda:
                entre_rondas += time.perf_counter() - t0
        segundos = time.perf_counter() - inicio
    finally:
        for s in servidores:
            s.cerrar()

    pasos_s = pasos / segundos
    exp_s = experiencias / segundos
    print(f"Tiempo real:            {segundos:.1f} s")
    print(f"Pasos de decisión:      {pasos}  ->  {pasos_s:.0f} por segundo")
    print(f"Experiencias (bots vivos x pasos): {experiencias}  ->  {exp_s:.0f} por segundo")
    print(f"Esperando entre rondas: {entre_rondas:.1f} s ({100 * entre_rondas / segundos:.0f} % del tiempo real)")
    print(f"Juego simulado:         {tiempo_juego:.0f} s  ->  {tiempo_juego / segundos:.1f} veces más rápido que el tiempo real")
    if rondas:
        print(f"Rondas terminadas:      {rondas}, duración media {np.mean(duraciones):.1f} s de juego")
        for r, n in sorted(razones.items()):
            print(f"    {RAZONES.get(r, r)}: {n}")
    print(f"Muertes de los bots de Python: {muertes}, enemigos eliminados por ellos: {kills}")
    if exp_s > 0:
        horas = 1_000_000 / exp_s / 3600
        print(f"\n1 millón de experiencias tardaría unas {horas:.1f} horas a esta velocidad"
              " (sin contar el tiempo que PPO usa para aprender).")


if __name__ == "__main__":
    main()
