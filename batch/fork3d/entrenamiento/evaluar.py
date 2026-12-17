#!/usr/bin/env python3
"""Pone a jugar versiones guardadas de los bots, sin aprender, y compara cómo juegan.

Cada modelo juega --rondas rondas contra la IA normal (las mismas reglas que al entrenar) y
se cuenta: rondas ganadas, de qué mueren sus motos, de qué mueren los rivales, cómo terminan
las rondas, qué acciones usan, a qué velocidad van y en qué piso andan.

    python3 evaluar.py --build ~/build-ded --src ~/armagetronad \\
        --modelo ~/tron3d/combate1/mejor.zip --modelo ~/tron3d/combate1/ultimo.zip

Por defecto las acciones se sortean con las probabilidades de la red, igual que al entrenar;
con --determinista siempre toma la más probable. Las arenas salen al azar: con unas
500 rondas por modelo, la diferencia de arenas se empareja.
"""

import argparse
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.modules.pop("tron3d", None)  # en Colab, otro %run debe tomar la versión nueva de tron3d.py
from tron3d import TronVecEnv  # noqa: E402

FILAS = [
    ("rondas", "Rondas jugadas"),
    ("rondas_ganadas_pct", "Rondas ganadas (%)"),
    ("ronda_media_s", "Duración media de ronda (s)"),
    ("fin_sin_motos_nuestras_pct", "Rondas que acaban sin motos nuestras (%)"),
    ("fin_queda_un_equipo_pct", "Rondas que acaban con un solo equipo (%)"),
    ("fin_por_tiempo_pct", "Rondas cortadas por tiempo (%)"),
    ("muertes", "Motos nuestras que murieron"),
    ("muere_sola_pct", "  chocó sola (%)"),
    ("muere_por_enemigo_pct", "  la eliminó un rival (%)"),
    ("muere_por_companero_pct", "  la eliminó un compañero (%)"),
    ("rivales_caidos_por_ronda", "Rivales caídos por ronda"),
    ("rivales_que_eliminamos_por_ronda", "  por nuestras estelas"),
    ("rivales_caidos_solos_por_ronda", "  por su cuenta"),
    ("companeros_eliminados_por_ronda", "Compañeros eliminados por ronda"),
    ("velocidad_media", "Velocidad media"),
    ("segundos_por_decision", "Segundos de juego por decisión (0.1 = bien)"),
    ("mayor_salto_s", "Mayor salto entre decisiones (s)"),
    ("accion_seguir_pct", "Acción: seguir (%)"),
    ("accion_izquierda_pct", "Acción: izquierda (%)"),
    ("accion_derecha_pct", "Acción: derecha (%)"),
    ("accion_frenar_pct", "Acción: frenar (%)"),
    ("accion_saltar_pct", "Acción: saltar (%)"),
    ("accion_derrape_izq_pct", "Acción: derrape izq. (%)"),
    ("accion_derrape_der_pct", "Acción: derrape der. (%)"),
    ("valle_pct", "Tiempo en el valle (%)"),
    ("piso0_pct", "Tiempo en el piso 0 (%)"),
    ("piso1_pct", "Tiempo en el piso 1 (%)"),
    ("piso2_pct", "Tiempo en el piso 2 (%)"),
]


def evaluar_modelo(ruta, args):
    from stable_baselines3 import PPO

    env = TronVecEnv(args.build, args.src, servidores=args.servidores, agentes=args.agentes,
                     espera_respuesta=args.espera)
    try:
        modelo = PPO.load(ruta, device="cpu")
        obs = env.reset()
        env.medidor.limpiar()
        inicio = time.time()
        aviso = args.rondas // 5
        while env.medidor.rondas < args.rondas:
            acciones, _ = modelo.predict(obs, deterministic=args.determinista)
            obs, _, _, _ = env.step(acciones)
            if aviso and env.medidor.rondas >= aviso:
                print(f"    {env.medidor.rondas} rondas ({time.time() - inicio:.0f} s)", flush=True)
                aviso += args.rondas // 5
        return env.medidor.resumen()
    finally:
        env.close()


def graficar(resultados, archivo=None):
    """Tres gráficas de barras lado a lado: cómo terminan las rondas y de qué mueren, de qué
    caen los rivales, y qué acciones usa cada versión."""
    import matplotlib.pyplot as plt
    import numpy as np

    grupos = [
        ("Rondas y muertes (%)", [("rondas_ganadas_pct", "ganadas"), ("fin_por_tiempo_pct", "cortadas\npor tiempo"),
                                  ("muere_sola_pct", "muere\nsola"), ("muere_por_enemigo_pct", "muere por\nrival"),
                                  ("muere_por_companero_pct", "muere por\ncompañero")]),
        ("Rivales caídos por ronda", [("rivales_caidos_por_ronda", "en total"),
                                      ("rivales_que_eliminamos_por_ronda", "por nosotros"),
                                      ("rivales_caidos_solos_por_ronda", "por su\ncuenta"),
                                      ("companeros_eliminados_por_ronda", "compañeros\neliminados")]),
        ("Acciones (%)", [("accion_seguir_pct", "seguir"), ("accion_izquierda_pct", "izq."),
                          ("accion_derecha_pct", "der."), ("accion_frenar_pct", "frenar"),
                          ("accion_saltar_pct", "saltar"), ("accion_derrape_izq_pct", "derrape\nizq."),
                          ("accion_derrape_der_pct", "derrape\nder.")]),
    ]
    nombres = list(resultados)
    fig, ejes = plt.subplots(1, 3, figsize=(17, 4.8), gridspec_kw={"width_ratios": [5, 4, 7]})
    ancho = 0.8 / len(nombres)
    for eje, (titulo, claves) in zip(ejes, grupos):
        x = np.arange(len(claves))
        for j, nombre in enumerate(nombres):
            valores = [resultados[nombre].get(c, float("nan")) for c, _ in claves]
            barras = eje.bar(x + (j - (len(nombres) - 1) / 2) * ancho, valores, ancho, label=nombre)
            eje.bar_label(barras, fmt="%.3g", fontsize=7, padding=1)
        eje.set_xticks(x, [etiqueta for _, etiqueta in claves], fontsize=8)
        eje.set_title(titulo)
        eje.grid(axis="y", alpha=0.3)
    fig.legend(*ejes[0].get_legend_handles_labels(), loc="upper center", ncol=len(nombres), fontsize=9)
    fig.tight_layout(rect=(0, 0, 1, 0.93))
    if archivo:
        fig.savefig(archivo, dpi=110)
    plt.show()


def main(argv=None):
    p = argparse.ArgumentParser(description="Compara versiones guardadas de los bots, sin aprender")
    p.add_argument("--build", default="~/build-ded", help="carpeta de compilación del servidor dedicado")
    p.add_argument("--src", default="~/armagetronad", help="carpeta del código")
    p.add_argument("--modelo", action="append", required=True, help="modelo .zip (se puede repetir)")
    p.add_argument("--rondas", type=int, default=500, help="rondas por modelo")
    p.add_argument("--servidores", type=int, default=2)
    p.add_argument("--agentes", type=int, default=3)
    p.add_argument("--determinista", action="store_true", help="siempre la acción más probable")
    p.add_argument("--espera", type=float, default=60)
    p.add_argument("--salida", help="carpeta donde guardar el resultado (evaluacion_FECHA.json y .png)")
    p.add_argument("--sin-grafica", action="store_true", help="solo la tabla")
    args = p.parse_args(argv)

    import torch
    torch.set_num_threads(1)

    resultados = {}
    for ruta in args.modelo:
        ruta = str(Path(ruta).expanduser())
        nombre = "/".join(Path(ruta).parts[-2:])
        print(f"Evaluando {nombre} ({args.rondas} rondas, "
              f"{'acción más probable' if args.determinista else 'acciones sorteadas como al entrenar'})...",
              flush=True)
        resultados[nombre] = evaluar_modelo(ruta, args)

    nombres = list(resultados)
    ancho = max(12, *(len(n) for n in nombres))
    print("\n" + " " * 44 + "".join(f"{n:>{ancho + 2}}" for n in nombres))
    for clave, etiqueta in FILAS:
        valores = [resultados[n].get(clave, float("nan")) for n in nombres]
        print(f"{etiqueta:<44}" + "".join(f"{v:>{ancho + 2}}" for v in valores))

    destino = None
    if args.salida:
        carpeta = Path(args.salida).expanduser()
        carpeta.mkdir(parents=True, exist_ok=True)
        destino = carpeta / f"evaluacion_{time.strftime('%Y%m%d_%H%M%S')}.json"
        destino.write_text(json.dumps({"rondas": args.rondas, "determinista": args.determinista,
                                       "modelos": resultados}, indent=2, ensure_ascii=False))
        print(f"\nGuardado en {destino}", flush=True)
    rapido = [n for n in nombres if resultados[n].get("segundos_por_decision", 0) > 0.12]
    if rapido:
        print(f"\n¡Ojo! El reloj del juego fue rápido para {', '.join(rapido)}: las motos decidían menos "
              "seguido de lo normal.", flush=True)
    if not args.sin_grafica:
        try:
            graficar(resultados, destino.with_suffix(".png") if destino else None)
        except ImportError:
            print("(sin matplotlib no hay gráfica)")
    return resultados


if __name__ == "__main__":
    main()
