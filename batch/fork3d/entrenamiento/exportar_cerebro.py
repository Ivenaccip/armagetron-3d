#!/usr/bin/env python3
"""Fase 5: convierte un modelo entrenado en el archivo que lee el juego (bots/bot3d.bin).

    python3 exportar_cerebro.py ~/tron3d/combate3/mejor.zip
    python3 exportar_cerebro.py ~/tron3d/combate3/mejor_politica.npz --salida ~/.armagetronad/var/bots/bot3d.bin

Acepta el .zip completo de Stable-Baselines3 o el .npz que guarda entrenar.py (politica.npz,
mejor_politica.npz). Solo copia la red que decide (92 -> capas -> 7); la del valor solo sirve
para entrenar. Por defecto escribe bots/bot3d.bin dentro del código del juego, que es el que
el juego trae; uno en ~/.armagetronad/var/bots/ tiene prioridad sobre ese. Formato: ver
src/tron/gBrain3D.h.
"""

import argparse
import struct
import sys
from pathlib import Path

import numpy as np

ACTIVACIONES = {"tanh": 1, "relu": 2}
REPO = Path(__file__).resolve().parents[3]


def capas_de_zip(ruta):
    """(pesos, sesgos) de cada capa de la red que decide, y su activación, desde un .zip de SB3."""
    import torch.nn as nn
    from stable_baselines3 import PPO

    pol = PPO.load(ruta, device="cpu").policy
    lineales = [m for m in pol.mlp_extractor.policy_net if isinstance(m, nn.Linear)] + [pol.action_net]
    otras = [m for m in pol.mlp_extractor.policy_net if not isinstance(m, nn.Linear)]
    activacion = type(otras[0]).__name__.lower() if otras else "tanh"
    capas = [(c.weight.detach().cpu().numpy(), c.bias.detach().cpu().numpy()) for c in lineales]
    return capas, activacion


def capas_de_npz(ruta):
    d = np.load(ruta)
    capas = []
    i = 0
    while f"w{i}" in d.files:
        capas.append((d[f"w{i}"], d[f"b{i}"]))
        i += 1
    return capas, str(d["activacion"]) if "activacion" in d.files else "tanh"


def escribir(capas, activacion, destino):
    if activacion not in ACTIVACIONES:
        raise ValueError(f"No sé escribir la activación {activacion!r} (sé {', '.join(ACTIVACIONES)}).")
    entradas, acciones = capas[0][0].shape[1], capas[-1][0].shape[0]
    datos = bytearray(b"B3D1")
    datos += struct.pack("<5i", 1, entradas, acciones, ACTIVACIONES[activacion], len(capas))
    anterior = entradas
    for w, b in capas:
        salidas, ent = w.shape
        if ent != anterior or b.shape != (salidas,):
            raise ValueError("Las capas no encajan entre sí.")
        datos += struct.pack("<2i", salidas, ent)
        datos += np.ascontiguousarray(w, dtype="<f4").tobytes()
        datos += np.ascontiguousarray(b, dtype="<f4").tobytes()
        anterior = salidas
    destino.parent.mkdir(parents=True, exist_ok=True)
    destino.write_bytes(bytes(datos))
    return entradas, acciones


def calificaciones(capas, activacion, obs):
    """Lo mismo que gBrainNet3D::Scores, en numpy (para comparar)."""
    a = np.asarray(obs, dtype=np.float64)
    for i, (w, b) in enumerate(capas):
        a = a @ w.T.astype(np.float64) + b.astype(np.float64)
        if i + 1 < len(capas):
            a = np.tanh(a) if activacion == "tanh" else np.maximum(a, 0)
    return a


def main(argv=None):
    p = argparse.ArgumentParser(description="Convierte un modelo entrenado en el archivo del juego")
    p.add_argument("modelo", help="mejor.zip, ultimo.zip, politica.npz...")
    p.add_argument("--salida", default=str(REPO / "bots" / "bot3d.bin"))
    args = p.parse_args(argv)

    ruta = Path(args.modelo).expanduser()
    capas, activacion = capas_de_zip(ruta) if ruta.suffix == ".zip" else capas_de_npz(ruta)
    destino = Path(args.salida).expanduser()
    entradas, acciones = escribir(capas, activacion, destino)
    numeros = sum(w.size + b.size for w, b in capas)
    forma = " -> ".join([str(entradas)] + [str(w.shape[0]) for w, _ in capas])
    print(f"Escrito {destino}: red {forma} ({activacion}), {numeros:,} números, "
          f"{destino.stat().st_size / 1024:.0f} KB.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
