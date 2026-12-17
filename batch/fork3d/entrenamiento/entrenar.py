#!/usr/bin/env python3
"""Fase 4: entrena a los bots con PPO (Stable-Baselines3) contra los bots normales del juego.

Python maneja un equipo entero (3 motos) en cada servidor; el otro equipo usa la IA de
siempre. Las tres motos comparten la misma red. En Colab lo arranca el cuaderno
entrenar_colab.ipynb; en tu máquina:

    python3 entrenar.py --build ~/build-ded --src ~/armagetronad --carpeta ~/tron3d/prueba1

Si la carpeta ya tiene un entrenamiento, sigue desde el último punto guardado (así una
sesión de Colab cortada no pierde nada). Para entrenar más, sube --pasos y vuelve a
correrlo con la misma carpeta. Lo que queda en la carpeta:

    ultimo.zip            el modelo completo, para seguir entrenando
    politica.npz          solo los pesos de la red que decide, para el juego (fase 5)
    progreso.csv          una fila por ronda de aprendizaje (cómo va mejorando)
    ajustes.json          con qué se entrenó
    copias/pasos_N.zip    una copia cada --copia-cada pasos, para comparar versiones
    mejor.zip             la versión que más rondas ganó (promedio de las últimas --ventana
    mejor_politica.npz    tandas); así una mala racha al final no se lleva lo mejor
    mejor.json            cuándo fue y cómo jugaba
    detalle.csv           cada 10 tandas, cómo juega: de qué mueren sus motos y los rivales,
                          cómo terminan las rondas, acciones, velocidad y pisos

La tasa de aprendizaje baja en línea recta hasta 0 al llegar a la meta (--pasos), para que
los cambios sean cada vez más finos y el bot no se desacomode al final.

Recompensa (--recompensa): "combate" premia eliminar enemigos y ganar la ronda; "basica",
la primera, premiaba sobre todo sobrevivir. Un entrenamiento que sigue usa la que tenía.
Con --desde, un entrenamiento nuevo arranca de un modelo guardado (por ejemplo una copia).

Los entrenamientos nuevos (también con --desde) usan lambda 0.98 (el crédito de un premio llega
unos 5 s atrás), tandas de 12,288 pasos, lotes de 1,024 y 5 pasadas por tanda; uno que sigue
conserva los suyos. --lambda, --tanda, --lote y --epocas los cambian.

Un "paso" es una decisión de una moto (cada 0.1 s de juego). Las motos muertas siguen
contando pasos hasta que acaba la ronda (reciben ceros), así que hay más pasos que
experiencias de motos vivas.
"""

import argparse
import csv
import json
import os
import re
import sys
import time
import traceback
from collections import deque
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.modules.pop("tron3d", None)  # en Colab, otro %run debe tomar la versión nueva de tron3d.py
from tron3d import AJUSTES_BASE, NUM_ACCIONES, RECOMPENSAS, TronVecEnv  # noqa: E402

PASO_SEG = float(re.search(r"TRAIN_STEP ([\d.]+)", AJUSTES_BASE).group(1))

COLUMNAS = ["pasos", "minutos", "pasos_por_seg", "vidas", "vida_media_s", "recompensa_media",
            "kills_por_vida", "murio_pct", "rondas", "gano_pct", "entropia", "perdida_valor",
            "kl", "recorte", "var_explicada"]


def guardar_atomico(ruta, escribir):
    """Escribe a un archivo temporal y lo renombra: si Colab se corta a la mitad, el
    archivo anterior sigue entero."""
    ruta = Path(ruta)
    tmp = ruta.with_name(ruta.stem + ".tmp" + ruta.suffix)
    escribir(tmp)
    os.replace(tmp, ruta)


def exportar_politica(modelo, ruta):
    """Guarda solo la red que decide (entradas -> capas -> 7 acciones) en un .npz:
    w0, b0, w1, b1, ... con w de forma (salidas, entradas). Es lo que el juego cargará
    en C en la fase 5; la red del valor solo sirve para entrenar."""
    import torch.nn as nn

    pol = modelo.policy
    capas = [m for m in pol.mlp_extractor.policy_net if isinstance(m, nn.Linear)] + [pol.action_net]
    act = [m for m in pol.mlp_extractor.policy_net if not isinstance(m, nn.Linear)]
    datos = {"activacion": np.array(type(act[0]).__name__.lower() if act else "ninguna"),
             "entradas": np.array(capas[0].in_features), "acciones": np.array(NUM_ACCIONES)}
    for i, capa in enumerate(capas):
        datos[f"w{i}"] = capa.weight.detach().cpu().numpy().astype(np.float32)
        datos[f"b{i}"] = capa.bias.detach().cpu().numpy().astype(np.float32)

    def escribir(tmp):
        with open(tmp, "wb") as f:
            np.savez(f, **datos)

    guardar_atomico(ruta, escribir)


def guardar(modelo, carpeta):
    guardar_atomico(carpeta / "ultimo.zip", lambda tmp: modelo.save(tmp))
    exportar_politica(modelo, carpeta / "politica.npz")


def tasa_lineal(inicial):
    """Tasa de aprendizaje que baja en línea recta: Stable-Baselines3 llama a la función con lo
    que falta para la meta (1 al empezar de cero, 0 al llegar)."""
    def tasa(falta):
        return inicial * max(0.0, falta)
    return tasa


def hacer_progreso(base):
    """Callback de Stable-Baselines3 que mide cómo juegan las motos y guarda el modelo."""

    class Progreso(base):
        def __init__(self, carpeta, agentes, guardar_cada, copia_cada, ventana=50):
            super().__init__()
            self.carpeta = carpeta
            self.agentes = agentes
            self.guardar_cada = guardar_cada
            self.copia_cada = copia_cada
            self.ventana = ventana

        def _on_training_start(self):
            n = self.training_env.num_envs
            self.en_vida = np.ones(n, dtype=bool)  # False: murió y espera el fin de la ronda
            self.acum_r = np.zeros(n)
            self.acum_pasos = np.zeros(n, dtype=np.int64)
            self.acum_kills = np.zeros(n, dtype=np.int64)
            self._limpiar()
            self.inicio = time.time()
            self.t_reporte = time.time()
            self.pasos_reporte = self.num_timesteps
            self.ultimo_guardado = self.num_timesteps
            self.ultima_copia = self.num_timesteps // self.copia_cada
            self.csv = self.carpeta / "progreso.csv"
            if not self.csv.exists():
                with open(self.csv, "w", newline="") as f:
                    csv.writer(f).writerow(COLUMNAS)
            # la mejor versión: rondas ganadas en las últimas `ventana` tandas
            self.historial = deque(maxlen=self.ventana)
            self.tandas = 0
            self.mejor = -1.0
            try:
                self.mejor = float(json.loads((self.carpeta / "mejor.json").read_text())["gano_pct"])
            except (OSError, ValueError, KeyError):
                pass

        def _limpiar(self):
            self.vidas_dur, self.vidas_r, self.vidas_k, self.vidas_murio = [], [], [], []
            self.rondas = self.ganadas = 0

        def _on_step(self):
            infos, dones, recompensas = self.locals["infos"], self.locals["dones"], self.locals["rewards"]
            for i, info in enumerate(infos):
                if self.en_vida[i]:
                    self.acum_r[i] += recompensas[i]
                    self.acum_pasos[i] += 1
                    self.acum_kills[i] += info.get("kills", 0)
                if not dones[i]:
                    continue
                if self.en_vida[i]:
                    self.vidas_dur.append(self.acum_pasos[i] * PASO_SEG)
                    self.vidas_r.append(self.acum_r[i])
                    self.vidas_k.append(self.acum_kills[i])
                    self.vidas_murio.append(not info.get("vivo", False))
                self.acum_r[i] = 0.0
                self.acum_pasos[i] = 0
                self.acum_kills[i] = 0
                if "razon" in info:  # terminó la ronda: todos empiezan vivos la siguiente
                    self.en_vida[i] = True
                    if i % self.agentes == 0:  # una vez por servidor
                        self.rondas += 1
                        self.ganadas += int(info.get("gano", False))
                else:  # murió a media ronda
                    self.en_vida[i] = False
            return True

        def _on_rollout_end(self):
            ahora = time.time()
            pasos = self.num_timesteps
            pps = (pasos - self.pasos_reporte) / max(1e-9, ahora - self.t_reporte)
            self.t_reporte, self.pasos_reporte = ahora, pasos
            v = self.logger.name_to_value

            def media(x):
                return float(np.mean(x)) if len(x) else float("nan")

            fila = {
                "pasos": pasos,
                "minutos": round((ahora - self.inicio) / 60, 2),
                "pasos_por_seg": round(pps, 1),
                "vidas": len(self.vidas_dur),
                "vida_media_s": round(media(self.vidas_dur), 3),
                "recompensa_media": round(media(self.vidas_r), 4),
                "kills_por_vida": round(media(self.vidas_k), 4),
                "murio_pct": round(100 * media(self.vidas_murio), 2),
                "rondas": self.rondas,
                "gano_pct": round(100 * self.ganadas / self.rondas, 2) if self.rondas else float("nan"),
                # de la actualización anterior (la de esta tanda viene justo después)
                "entropia": round(-v["train/entropy_loss"], 4) if "train/entropy_loss" in v else "",
                "perdida_valor": round(v["train/value_loss"], 5) if "train/value_loss" in v else "",
                "kl": round(v["train/approx_kl"], 5) if "train/approx_kl" in v else "",
                "recorte": round(v["train/clip_fraction"], 4) if "train/clip_fraction" in v else "",
                "var_explicada": round(v["train/explained_variance"], 4) if "train/explained_variance" in v else "",
            }
            # el archivo completo de nuevo (y no un append): así Google Drive lo sube cada vez
            anterior = self.csv.read_text() if self.csv.exists() else ""
            linea = ",".join(str(fila[c]) for c in COLUMNAS) + "\n"
            guardar_atomico(self.csv, lambda tmp: tmp.write_text(anterior + linea))

            entropia = f"{fila['entropia']:.2f}" if fila["entropia"] != "" else "  - "
            print(f"{pasos:>11,} pasos | {fila['minutos']:6.1f} min | {pps:5.0f}/s | "
                  f"vida media {fila['vida_media_s']:5.1f} s | kills/vida {fila['kills_por_vida']:.2f} | "
                  f"rondas ganadas {fila['gano_pct']:5.1f} % de {fila['rondas']} | entropía {entropia}",
                  flush=True)
            self.historial.append((self.rondas, self.ganadas, len(self.vidas_dur), sum(self.vidas_k),
                                   sum(self.vidas_dur)))
            self._limpiar()
            self.tandas += 1
            if self.tandas % 10 == 0:
                self._quiza_mejor(pasos)
                self._detalle(pasos)

            if pasos - self.ultimo_guardado >= self.guardar_cada:
                guardar(self.model, self.carpeta)
                self.ultimo_guardado = pasos
            if pasos // self.copia_cada > self.ultima_copia:
                self.ultima_copia = pasos // self.copia_cada
                (self.carpeta / "copias").mkdir(exist_ok=True)
                destino = self.carpeta / "copias" / f"pasos_{pasos}.zip"
                guardar_atomico(destino, lambda tmp: self.model.save(tmp))
                print(f"    copia guardada: {destino.name}", flush=True)

        def _detalle(self, pasos):
            """Cada 10 tandas: cómo juega (detalle.csv y una línea en pantalla)."""
            medidor = getattr(self.training_env, "medidor", None)
            if medidor is None or medidor.rondas == 0:
                return
            r = medidor.resumen()
            medidor.limpiar()
            archivo = self.carpeta / "detalle.csv"
            claves = ["pasos"] + list(r)
            anterior = archivo.read_text() if archivo.exists() else ",".join(claves) + "\n"
            linea = ",".join(str(pasos if c == "pasos" else r[c]) for c in claves) + "\n"
            guardar_atomico(archivo, lambda tmp: tmp.write_text(anterior + linea))
            derrapa = r["accion_derrape_izq_pct"] + r["accion_derrape_der_pct"]
            if r["segundos_por_decision"] > 0.12:
                print(f"    ¡Ojo! El reloj del juego va rápido: {r['segundos_por_decision']:.2f} s de juego por decisión "
                      f"(deberían ser 0.10; el mayor salto fue de {r['mayor_salto_s']:.2f} s).", flush=True)
            print(f"    cómo juega (10 tandas): sus motos mueren solas {r['muere_sola_pct']:.0f} %, por rival "
                  f"{r['muere_por_enemigo_pct']:.0f} % | rivales caídos por ronda {r['rivales_caidos_por_ronda']:.1f} "
                  f"(por nosotros {r['rivales_que_eliminamos_por_ronda']:.1f}) | frena {r['accion_frenar_pct']:.0f} %, "
                  f"salta {r['accion_saltar_pct']:.0f} %, derrapa {derrapa:.0f} %", flush=True)

        def _quiza_mejor(self, pasos):
            """Si las últimas `ventana` tandas ganaron más rondas que la mejor versión hasta ahora,
            guarda esta como la mejor."""
            if len(self.historial) < self.ventana:
                return
            rondas = sum(h[0] for h in self.historial)
            if rondas == 0:
                return
            gano = 100.0 * sum(h[1] for h in self.historial) / rondas
            if gano <= self.mejor:
                return
            self.mejor = gano
            vidas = sum(h[2] for h in self.historial)
            datos = {"pasos": pasos, "gano_pct": round(gano, 2), "rondas": rondas,
                     "kills_por_vida": round(sum(h[3] for h in self.historial) / max(1, vidas), 3),
                     "vida_media_s": round(sum(h[4] for h in self.historial) / max(1, vidas), 2),
                     "tandas": self.ventana}
            guardar_atomico(self.carpeta / "mejor.zip", lambda tmp: self.model.save(tmp))
            exportar_politica(self.model, self.carpeta / "mejor_politica.npz")
            guardar_atomico(self.carpeta / "mejor.json",
                            lambda tmp: tmp.write_text(json.dumps(datos, indent=2)))
            print(f"    nueva mejor versión: gana {gano:.1f} % de {rondas} rondas (mejor.zip)", flush=True)

    return Progreso


def main(argv=None):
    p = argparse.ArgumentParser(description="Entrena a los bots de Armagetron 3D con PPO")
    p.add_argument("--build", default="~/build-ded", help="carpeta de compilación del servidor dedicado")
    p.add_argument("--src", default="~/armagetronad", help="carpeta del código")
    p.add_argument("--carpeta", required=True, help="dónde guardar el entrenamiento (y de dónde seguirlo)")
    p.add_argument("--pasos", type=int, default=2_000_000, help="meta total de pasos")
    p.add_argument("--servidores", type=int, default=1, help="servidores al mismo tiempo")
    p.add_argument("--agentes", type=int, default=3, help="motos que maneja Python en cada servidor")
    p.add_argument("--guardar-cada", type=int, default=100_000, help="pasos entre guardados")
    p.add_argument("--copia-cada", type=int, default=1_000_000, help="pasos entre copias que no se borran")
    p.add_argument("--semilla", type=int, default=1)
    p.add_argument("--hilos", type=int, default=1, help="hilos de PyTorch (1 deja el otro núcleo a los servidores)")
    p.add_argument("--espera", type=float, default=60,
                   help="segundos sin respuesta para dar un servidor por colgado y reiniciarlo")
    p.add_argument("--tasa", type=float, default=3e-4,
                   help="tasa de aprendizaje al empezar; baja en línea recta hasta 0 en la meta")
    p.add_argument("--ventana", type=int, default=50,
                   help="tandas que se promedian para elegir la mejor versión")
    p.add_argument("--recompensa", choices=sorted(RECOMPENSAS),
                   help="combate (premia pelear y ganar) o basica (sobre todo sobrevivir); "
                        "por defecto, la que ya usaba la carpeta o combate si es nueva")
    p.add_argument("--gamma", type=float,
                   help="cuánto pesa el futuro; por defecto la del modelo, o 0.995 (unos 20 s) si es nuevo")
    p.add_argument("--desde", help="modelo .zip del que arranca un entrenamiento nuevo (una copia, mejor.zip...)")
    p.add_argument("--lambda", dest="lam", type=float,
                   help="lambda de GAE (hasta dónde llega el crédito; nuevos: 0.98)")
    p.add_argument("--tanda", type=int, help="pasos por tanda, sumando todas las motos (nuevos: 12288)")
    p.add_argument("--lote", type=int, help="pasos por lote al aprender (nuevos: 1024)")
    p.add_argument("--epocas", type=int, help="pasadas sobre cada tanda (nuevos: 5)")
    args = p.parse_args(argv)

    import torch
    from stable_baselines3 import PPO
    from stable_baselines3.common.callbacks import BaseCallback

    torch.set_num_threads(args.hilos)
    carpeta = Path(args.carpeta).expanduser()
    carpeta.mkdir(parents=True, exist_ok=True)
    ultimo = carpeta / "ultimo.zip"
    reanuda = ultimo.exists()
    registro_previo = {}
    try:
        registro_previo = json.loads((carpeta / "ajustes.json").read_text())
    except (OSError, ValueError):
        pass
    if args.desde and reanuda:
        print(f"La carpeta ya tiene un entrenamiento; sigo ese e ignoro --desde {args.desde}.", flush=True)
    desde = Path(args.desde).expanduser() if args.desde and not reanuda else None
    if desde is not None and not desde.exists():
        raise FileNotFoundError(f"No encuentro {desde}")
    # la recompensa: la pedida, o la que ya usaba esta carpeta (las primeras no lo anotaban: basica)
    nombre_recompensa = args.recompensa or (registro_previo.get("recompensa", "basica") if reanuda else "combate")
    recompensa = RECOMPENSAS[nombre_recompensa]

    print(f"Arrancando {args.servidores} servidor(es), {args.agentes} motos de Python en cada uno; "
          f"recompensa '{nombre_recompensa}'...", flush=True)
    env = TronVecEnv(args.build, args.src, servidores=args.servidores, agentes=args.agentes, recompensa=recompensa,
                     espera_respuesta=args.espera, carpeta_diagnosticos=carpeta)
    modelo = None
    try:
        tasa = tasa_lineal(args.tasa)
        nuevo = not reanuda  # entrenamiento nuevo (de cero o --desde): toma los valores nuevos por defecto
        ppo = {
            "gamma": args.gamma or (0.995 if nuevo else None),
            "gae_lambda": args.lam or (0.98 if nuevo else None),
            "n_steps": max(64, (args.tanda or (12288 if nuevo else 0)) // env.num_envs) if (args.tanda or nuevo) else None,
            "batch_size": args.lote or (1024 if nuevo else None),
            "n_epochs": args.epocas or (5 if nuevo else None),
        }
        ppo = {k: v for k, v in ppo.items() if v is not None}
        if reanuda or desde is not None:
            cambios = {"learning_rate": tasa, "lr_schedule": tasa, **ppo}
            modelo = PPO.load(ultimo if reanuda else desde, env=env, device="cpu", custom_objects=cambios)
            if reanuda:
                print(f"Sigo el entrenamiento de {carpeta} desde {modelo.num_timesteps:,} pasos.", flush=True)
            else:
                print(f"Entrenamiento nuevo en {carpeta}, arrancando de {desde.name} "
                      f"({modelo.num_timesteps:,} pasos).", flush=True)
            if not reanuda or args.recompensa or ppo:
                registro = dict(registro_previo, recompensa=nombre_recompensa, gamma=modelo.gamma,
                                gae_lambda=modelo.gae_lambda, n_steps=modelo.n_steps, batch_size=modelo.batch_size,
                                n_epochs=modelo.n_epochs, servidores=args.servidores, agentes=args.agentes,
                                learning_rate=f"{args.tasa} bajando en línea recta hasta 0 en la meta")
                if desde is not None:
                    registro["desde"] = str(desde)
                (carpeta / "ajustes.json").write_text(json.dumps(registro, indent=2, ensure_ascii=False))
        else:
            ajustes = dict(
                learning_rate=tasa, n_steps=ppo["n_steps"], batch_size=ppo["batch_size"], n_epochs=ppo["n_epochs"],
                gamma=ppo["gamma"], gae_lambda=ppo["gae_lambda"], clip_range=0.2, ent_coef=0.01, vf_coef=0.5,
                max_grad_norm=0.5,
                policy_kwargs=dict(net_arch=dict(pi=[128, 128], vf=[128, 128]), activation_fn=torch.nn.Tanh),
            )
            modelo = PPO("MlpPolicy", env, seed=args.semilla, device="cpu", verbose=0, **ajustes)
            registro = dict(ajustes, policy_kwargs="pi=[128,128] vf=[128,128] tanh",
                            learning_rate=f"{args.tasa} bajando en línea recta hasta 0 en la meta",
                            recompensa=nombre_recompensa, servidores=args.servidores, agentes=args.agentes, semilla=args.semilla,
                            ajustes_servidor=AJUSTES_BASE, paso_seg=PASO_SEG)
            (carpeta / "ajustes.json").write_text(json.dumps(registro, indent=2, ensure_ascii=False))
            print(f"Entrenamiento nuevo en {carpeta}.", flush=True)

        print(f"PPO: gamma {modelo.gamma}, lambda {modelo.gae_lambda}, tanda de {modelo.n_steps * env.num_envs:,} "
              f"pasos, lotes de {modelo.batch_size}, {modelo.n_epochs} pasadas.", flush=True)
        faltan = args.pasos - modelo.num_timesteps
        if faltan <= 0:
            print(f"Ya llegó a {modelo.num_timesteps:,} pasos (la meta era {args.pasos:,}). "
                  "Sube --pasos para seguir.", flush=True)
            return modelo
        print(f"Meta: {args.pasos:,} pasos (faltan {faltan:,}). Tasa de aprendizaje ahora "
              f"{tasa(faltan / args.pasos):.2e}, baja hasta 0 en la meta. Una línea por tanda de aprendizaje.\n",
              flush=True)
        progreso = hacer_progreso(BaseCallback)(carpeta, args.agentes, args.guardar_cada, args.copia_cada,
                                                args.ventana)
        modelo.learn(faltan, callback=progreso, reset_num_timesteps=not (reanuda or desde is not None))
        print("\nLlegó a la meta.", flush=True)
    except KeyboardInterrupt as e:
        donde = traceback.extract_tb(e.__traceback__)[-1]
        print(f"\nDetenido a mano (estaba en {Path(donde.filename).name}:{donde.lineno}, {donde.name}).", flush=True)
    finally:
        if modelo is not None:
            guardar(modelo, carpeta)
            print(f"Guardado en {carpeta} ({modelo.num_timesteps:,} pasos).", flush=True)
        if env.reinicios:
            print(f"Servidores reiniciados por colgarse o caerse: {env.reinicios} "
                  f"(los diagnósticos están en {carpeta}, colgado_*.txt).", flush=True)
        env.close()
    return modelo


if __name__ == "__main__":
    main()
