"""Conexión entre Python y el servidor de Armagetron 3D en modo entrenamiento.

El servidor dedicado (sin gráficos) abre un socket Unix, espera a Python y corre con
un reloj virtual: no espera al tiempo real, simula tan rápido como puede la
computadora, al paso de Python. Cada TRAIN_STEP segundos de juego (0.1) manda lo que
ve cada bot que maneja Python (92 números de gObserve) y lo que pasó desde el paso
anterior; Python contesta con una acción por bot.

Piezas:
    ServidorTron      arranca un servidor, se conecta y habla con él paso a paso
    Estado            lo que el servidor manda en cada paso
    recompensa_basica la recompensa por defecto, calculada aquí y no en el juego
    TronVecEnv        entorno vectorizado para Stable-Baselines3 (cada bot es un env)

El formato de los mensajes está descrito en src/tron/gTrain3D.cpp.
"""

import os
import shutil
import socket
from collections import Counter
import struct
import subprocess
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

import numpy as np

ACCIONES = ["seguir", "izquierda", "derecha", "frenar", "saltar", "derrape_izq", "derrape_der"]
NUM_ACCIONES = len(ACCIONES)

# lugares en las 92 observaciones (ver src/tron/gObserve.h)
OBS_ALTURA = 57         # altura / 10 (pisos a 0, 3 y 6)
OBS_RIVALES_VIVOS = 91  # rivales vivos / 8

MAGIA = 0x31443354
_CABECERA = struct.Struct("<Iiiiiiiif")

RAZONES = {
    0: "sigue",
    1: "el juego terminó la ronda por su cuenta",
    2: "ningún agente vivo",
    3: "queda un solo equipo",
    4: "límite de tiempo",
}

# ajustes del servidor en modo entrenamiento; TRAIN_SOCKET y TRAIN_AGENTS se agregan solos
AJUSTES_BASE = """\
# rondas solo con bots, azul contra rojo, 3 contra 3
HEADLESS_AI_ONLY 1
TWO_TEAMS 1
NUM_AIS 6
MIN_PLAYERS 6
AI_IQ 80
# arena procedural (una nueva en cada partida), con derrape y saltos
ARENA_3D 7
DRIFT 1
# una partida = 10 rondas; luego arena nueva
LIMIT_ROUNDS 10
LIMIT_SCORE 100000000
# sin diario de partidas
PLAYER_LOG 0
# sin zona de victoria: en un servidor dedicado aparece a los 60 s de ronda y la termina por
# su cuenta (en el juego de un jugador ya viene apagada)
WIN_ZONE_MIN_ROUND_TIME 1000000
WIN_ZONE_MIN_LAST_DEATH 1000000
# el reloj del juego siempre a velocidad normal: el servidor dedicado trae FINISH_TYPE 2, que
# acelera el juego hasta 16x cuando no hay humanos vivos (o sea, siempre en el entrenamiento), y
# entonces las motos de Python decidían cada 0.8 s de juego en vez de cada 0.1 s
FINISH_TYPE 3
# sin límite de tiempo por partida (30 min en el servidor dedicado): con rondas largas cortaba
# rondas a la mitad
LIMIT_TIME 100000
# los rivales con la IA de siempre, no con la red entrenada de la fase 5 (bots/bot3d.bin)
AI_BRAIN_3D 0
# una decisión cada 0.1 s de juego; rondas cortadas a los 120 s
TRAIN_STEP 0.1
TRAIN_FRAME 0.05
TRAIN_FRAME_IDLE 0.25
TRAIN_MAX_TIME 120
"""


class ServidorCaido(ConnectionError):
    """El servidor dejó de contestar (colgado) o se cerró (se cayó)."""

    def __init__(self, mensaje, colgado):
        super().__init__(mensaje)
        self.colgado = colgado


@dataclass
class Estado:
    """Lo que manda el servidor en un paso. Los arreglos tienen una fila por agente."""

    nueva: bool          # primer paso de una ronda nueva
    terminada: bool      # la ronda se acabó (ya no hay que decidir nada en ella)
    razon: int           # por qué se acabó (ver RAZONES)
    ronda: int           # rondas empezadas hasta ahora
    ganador: int         # equipo que quedó vivo al final, -1 si ninguno
    tiempo: float        # segundos de juego de la ronda
    equipo: np.ndarray   # equipo de cada agente (-1: no hay bot en ese lugar)
    vivo: np.ndarray     # 1 si su moto está viva
    murio: np.ndarray    # 1 si murió desde el paso anterior
    matado_por: np.ndarray  # lugar del agente que se llevó el crédito; -1 nadie, -2 un bot normal
    kills: np.ndarray       # enemigos que eliminó desde el paso anterior
    teamkills: np.ndarray   # compañeros que eliminó desde el paso anterior
    velocidad: np.ndarray
    distancia: np.ndarray   # cuánto avanzó desde el paso anterior
    obs: np.ndarray         # (agentes, 92) lo que ve; ceros si está muerto


def preparar_carpetas(build, src, trabajo):
    """Arma las carpetas de datos y configuración que necesita el servidor (como regression.sh)."""
    build, src, trabajo = Path(build), Path(src), Path(trabajo)
    datos = trabajo / "data"
    (datos / "language").mkdir(parents=True, exist_ok=True)
    for nombre in ("config", "userconfig", "var", "userdata"):
        (trabajo / nombre).mkdir(parents=True, exist_ok=True)
    for entrada in src.iterdir():
        if entrada.name == "language":
            continue
        enlace = datos / entrada.name
        if not enlace.exists() and not enlace.is_symlink():
            enlace.symlink_to(entrada.resolve())
    for archivo in (src / "language").glob("*.txt"):
        (datos / "language" / archivo.name).write_bytes(archivo.read_bytes())
    (datos / "language" / "languages.txt").write_bytes((build / "language" / "languages.txt").read_bytes())
    for archivo in (src / "config").glob("*.cfg"):
        (trabajo / "config" / archivo.name).write_bytes(archivo.read_bytes())
    for nombre in ("aiplayers.cfg", "rc.config"):
        (trabajo / "config" / nombre).write_bytes((build / "config" / nombre).read_bytes())


class ServidorTron:
    """Un servidor en modo entrenamiento y la conexión con él.

    build:   carpeta de compilación del servidor dedicado (configure --enable-dedicated)
    src:     carpeta del código (la de git)
    agentes: cuántos bots maneja Python (se toman equipo por equipo; 3 = un equipo entero)
    ajustes: texto con ajustes extra para el servidor (se agregan al final)
    espera_respuesta: segundos de tiempo real sin respuesta para dar al servidor por colgado
        (un paso normal tarda milisegundos)
    """

    _contador = 0

    def __init__(self, build, src, agentes=3, ajustes="", carpeta=None, espera=60, espera_respuesta=60):
        self.build = Path(build).expanduser().resolve()
        self.src = Path(src).expanduser().resolve()
        self.agentes = agentes
        programa = self.build / "src" / "armagetronad_main"
        if not programa.exists():
            raise FileNotFoundError(
                f"No encuentro {programa}. Compila el servidor con compilar_servidor.sh primero.")

        ServidorTron._contador += 1
        self.trabajo = Path(carpeta) if carpeta else Path(tempfile.mkdtemp(prefix="tron3d_"))
        preparar_carpetas(self.build, self.src, self.trabajo)
        self.ruta_socket = f"/tmp/tron3d_{os.getpid()}_{ServidorTron._contador}.sock"
        if os.path.exists(self.ruta_socket):
            os.unlink(self.ruta_socket)
        (self.trabajo / "config" / "autoexec.cfg").write_text(
            AJUSTES_BASE + f"TRAIN_AGENTS {agentes}\nTRAIN_SOCKET {self.ruta_socket}\n" + ajustes + "\n")

        self.log = open(self.trabajo / "servidor.log", "w")
        t = self.trabajo
        self.proc = subprocess.Popen(
            [str(programa), "--datadir", str(t / "data"), "--configdir", str(t / "config"),
             "--userconfigdir", str(t / "userconfig"), "--vardir", str(t / "var"),
             "--userdatadir", str(t / "userdata")],
            cwd=str(self.build), stdin=subprocess.DEVNULL, stdout=self.log, stderr=subprocess.STDOUT)

        self.sock = None
        limite = time.time() + espera
        while self.sock is None:
            if self.proc.poll() is not None:
                raise RuntimeError("El servidor se cerró al arrancar. Últimas líneas de "
                                   f"{self.trabajo / 'servidor.log'}:\n{self.ultimas_lineas()}")
            if time.time() > limite:
                self.cerrar()
                raise TimeoutError("El servidor no abrió el socket a tiempo. Revisa "
                                   f"{self.trabajo / 'servidor.log'}:\n{self.ultimas_lineas()}")
            if os.path.exists(self.ruta_socket):
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                try:
                    s.connect(self.ruta_socket)
                    self.sock = s
                except OSError:
                    s.close()
            if self.sock is None:
                time.sleep(0.05)
        self.sock.settimeout(espera_respuesta)
        self.espera_respuesta = espera_respuesta

        self._dtype = np.dtype([("i", "<i4", 6), ("f", "<f4", 2), ("obs", "<f4", 92)])

    def ultimas_lineas(self, n=15):
        try:
            self.log.flush()
            lineas = (self.trabajo / "servidor.log").read_text(errors="replace").splitlines()
            return "\n".join(lineas[-n:])
        except OSError:
            return ""

    def _leer(self, n):
        datos = bytearray(n)
        vista = memoryview(datos)
        leidos = 0
        while leidos < n:
            try:
                r = self.sock.recv_into(vista[leidos:], n - leidos)
            except socket.timeout:
                raise ServidorCaido(f"dejó de contestar ({self.espera_respuesta:.0f} s sin respuesta)",
                                    colgado=True) from None
            except OSError as e:
                raise ServidorCaido(f"se cerró ({e})", colgado=False) from None
            if r == 0:
                raise ServidorCaido("se cerró", colgado=False)
            leidos += r
        return bytes(datos)

    def recibir(self):
        """Espera el siguiente mensaje del servidor y lo devuelve como Estado."""
        magia, version, agentes, valores, flags, razon, ronda, ganador, tiempo = \
            _CABECERA.unpack(self._leer(_CABECERA.size))
        if magia != MAGIA:
            raise ConnectionError("El servidor mandó algo que no entiendo (¿versiones distintas?).")
        if valores != 92:
            raise ConnectionError(f"El servidor manda {valores} números por bot y aquí se esperan 92.")
        self._dtype = np.dtype([("i", "<i4", 6), ("f", "<f4", 2), ("obs", "<f4", valores)])
        datos = np.frombuffer(self._leer(self._dtype.itemsize * agentes), dtype=self._dtype, count=agentes)
        i, f = datos["i"], datos["f"]
        return Estado(
            nueva=bool(flags & 1), terminada=bool(flags & 2), razon=razon, ronda=ronda,
            ganador=ganador, tiempo=tiempo,
            equipo=i[:, 0].copy(), vivo=i[:, 1].copy(), murio=i[:, 2].copy(),
            matado_por=i[:, 3].copy(), kills=i[:, 4].copy(), teamkills=i[:, 5].copy(),
            velocidad=f[:, 0].copy(), distancia=f[:, 1].copy(), obs=datos["obs"].copy())

    def enviar(self, acciones, parar=False):
        """Manda una acción por agente (números de 0 a 6, ver ACCIONES)."""
        acciones = np.asarray(acciones, dtype=np.uint8).reshape(-1)
        if len(acciones) != self.agentes:
            raise ValueError(f"Se esperaban {self.agentes} acciones y llegaron {len(acciones)}.")
        try:
            self.sock.sendall(struct.pack("<i", 1 if parar else 0) + acciones.tobytes())
        except OSError:
            pass  # si se cayó, se nota al leer la respuesta

    def diagnostico(self, que_paso, contexto=""):
        """Junta lo que sirve para encontrar por qué se colgó o se cayó: si usa CPU (un
        ciclo infinito) o no (esperando algo), en qué función está (con gdb, si está
        instalado) y las últimas líneas de su log."""
        partes = [f"El servidor {que_paso}.", f"Proceso {self.proc.pid}, carpeta {self.trabajo}"]
        if contexto:
            partes.append(contexto)
        vivo = self.proc.poll() is None
        if not vivo:
            partes.append(f"El proceso ya terminó (código {self.proc.returncode}; negativo = señal, -11 = segfault).")
        else:
            def cpu():
                with open(f"/proc/{self.proc.pid}/stat") as f:
                    campos = f.read().rsplit(")", 1)[1].split()
                return int(campos[11]) + int(campos[12])
            try:
                antes = cpu()
                time.sleep(2)
                uso = 100 * (cpu() - antes) / (2 * os.sysconf("SC_CLK_TCK"))
                partes.append(f"Uso de CPU en 2 s: {uso:.0f} % "
                              + ("(está girando: probablemente un ciclo infinito)" if uso > 50
                                 else "(está quieto: esperando algo)"))
            except (OSError, ValueError, IndexError) as e:
                partes.append(f"No pude medir su CPU: {e}")
            if shutil.which("gdb"):
                try:
                    r = subprocess.run(["gdb", "-p", str(self.proc.pid), "-batch", "-ex", "set pagination off",
                                        "-ex", "thread apply all bt 40"],
                                       capture_output=True, text=True, timeout=90)
                    pila = [l for l in r.stdout.splitlines() if l.startswith(("#", "Thread"))]
                    partes.append("Dónde está (gdb):\n" + ("\n".join(pila) if pila else r.stdout[-3000:] + r.stderr[-1000:]))
                except (OSError, subprocess.TimeoutExpired) as e:
                    partes.append(f"gdb no pudo: {e}")
            else:
                partes.append("Sin gdb no puedo ver en qué función está (apt-get install gdb).")
        partes.append("Últimas líneas del log:\n" + self.ultimas_lineas(40))
        return "\n\n".join(partes)

    def matar(self):
        """Termina el servidor de golpe (para uno colgado)."""
        if self.sock is not None:
            self.sock.close()
            self.sock = None
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait()
        self.log.close()
        if os.path.exists(self.ruta_socket):
            os.unlink(self.ruta_socket)

    def cerrar(self):
        """Pide al servidor que se detenga y espera a que termine."""
        if self.sock is not None:
            try:
                self.sock.sendall(struct.pack("<i", 1) + bytes(self.agentes))
            except OSError:
                pass
            self.sock.close()
            self.sock = None
        if self.proc.poll() is None:
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
        if not self.log.closed:
            self.log.close()
        if os.path.exists(self.ruta_socket):
            os.unlink(self.ruta_socket)


def recompensa_basica(antes, ahora):
    """Recompensa por defecto para cada agente en un paso (de 'antes' a 'ahora').

    +0.01  por cada paso que sigue vivo (≈ +0.1 por segundo)
    -1     al morir
    +1     por cada enemigo que elimina; -1 por cada compañero
    +1     si la ronda termina y su equipo es el que quedó vivo
    Los agentes que ya estaban muertos reciben 0.
    Es solo un punto de partida: se puede cambiar sin recompilar el juego.
    """
    vivo_antes = antes.vivo.astype(bool)
    vivo_ahora = ahora.vivo.astype(bool)
    murio = ahora.murio.astype(bool)
    r = 0.01 * (vivo_antes & vivo_ahora)
    r = r - 1.0 * murio
    r = r + 1.0 * ahora.kills - 1.0 * ahora.teamkills
    if ahora.terminada and ahora.ganador >= 0:
        r = r + 1.0 * ((ahora.equipo == ahora.ganador) & vivo_antes)
    r[~vivo_antes & ~murio] = 0.0
    return r.astype(np.float32)


def recompensa_combate(antes, ahora):
    """Recompensa que premia pelear y ganar la ronda, no solo sobrevivir.

    +0.002 por cada paso que sigue vivo (≈ +0.02 por segundo: vivir sirve, pero ya no es casi
           toda la recompensa como en recompensa_basica, donde una vida de 20 s valía +2)
    -1     al morir
    +1.5   por cada enemigo que elimina; -1.5 por cada compañero
    +2     si la ronda termina y su equipo es el que quedó vivo
    Los agentes que ya estaban muertos reciben 0.
    """
    vivo_antes = antes.vivo.astype(bool)
    vivo_ahora = ahora.vivo.astype(bool)
    murio = ahora.murio.astype(bool)
    r = 0.002 * (vivo_antes & vivo_ahora)
    r = r - 1.0 * murio
    r = r + 1.5 * ahora.kills - 1.5 * ahora.teamkills
    if ahora.terminada and ahora.ganador >= 0:
        r = r + 2.0 * ((ahora.equipo == ahora.ganador) & vivo_antes)
    r[~vivo_antes & ~murio] = 0.0
    return r.astype(np.float32)


RECOMPENSAS = {"basica": recompensa_basica, "combate": recompensa_combate}


class Medidor:
    """Cuenta cómo juegan las motos de Python, para ver qué hacen y no solo cuánto ganan:
    de qué mueren, cómo terminan las rondas, de qué mueren los rivales, qué acciones usan,
    a qué velocidad van y en qué piso andan. TronVecEnv lo llena en cada paso."""

    PISOS = ("valle", "piso 0", "piso 1", "piso 2")

    def __init__(self):
        self.limpiar()

    def limpiar(self):
        self.pasos_vivos = 0
        self.acciones = np.zeros(NUM_ACCIONES, dtype=np.int64)
        self.suma_velocidad = 0.0
        self.pisos = Counter()
        self.muertes = Counter()      # sola, enemigo, compañero
        self.kills = 0
        self.teamkills = 0
        self.rondas = 0
        self.ganadas = 0
        self.razones = Counter()
        self.segundos_ronda = 0.0
        self.rivales_caidos = 0       # rivales que murieron mientras alguna moto nuestra los veía
        self.cortes = Counter()       # rondas cortadas por tiempo: ventaja, empate, desventaja
        self.vivas_al_corte = 0       # motos nuestras vivas al cortar por tiempo (suma)
        self.rivales_al_corte = 0     # rivales vivos al cortar por tiempo (suma)
        self.decisiones = 0           # pasos dentro de una ronda, para medir el reloj del juego
        self.segundos_decisiones = 0.0
        self.mayor_salto = 0.0
        self._rondas_en_curso = {}    # servidor -> [rivales al empezar, menos rivales vistos]

    def paso(self, servidor, antes, ahora, acciones):
        # segundos de juego entre dos decisiones (deberían ser TRAIN_STEP, 0.1)
        dt = float(ahora.tiempo) - float(antes.tiempo)
        if not ahora.terminada and not ahora.nueva and 0 < dt < 30:
            self.decisiones += 1
            self.segundos_decisiones += dt
            self.mayor_salto = max(self.mayor_salto, dt)
        vivo = antes.vivo.astype(bool)
        for k in np.flatnonzero(vivo):
            self.pasos_vivos += 1
            self.acciones[int(acciones[k])] += 1
            self.suma_velocidad += float(antes.velocidad[k])
            z = 10.0 * float(antes.obs[k][OBS_ALTURA])
            self.pisos["valle" if z < -1.5 else f"piso {min(2, max(0, int(round(z / 3))))}"] += 1
        for k in np.flatnonzero(ahora.murio):
            quien = int(ahora.matado_por[k])
            self.muertes["enemigo" if quien == -2 else ("sola" if quien < 0 else "compañero")] += 1
        self.kills += int(ahora.kills.sum())
        self.teamkills += int(ahora.teamkills.sum())

        # rivales vivos, según lo que ven las motos vivas (antes del paso y después)
        vistos = [round(8 * float(e.obs[k][OBS_RIVALES_VIVOS]))
                  for e in (antes, ahora) for k in np.flatnonzero(e.vivo)]
        ronda = self._rondas_en_curso.get(servidor)
        if ronda is None and vistos:
            ronda = self._rondas_en_curso[servidor] = [max(vistos), max(vistos)]
        if ronda is not None and vistos:
            ronda[1] = min(ronda[1], min(vistos))

        if ahora.terminada:
            self.rondas += 1
            self.razones[int(ahora.razon)] += 1
            self.segundos_ronda += float(ahora.tiempo)
            gano = ahora.ganador >= 0 and bool((ahora.equipo == ahora.ganador).any())
            self.ganadas += int(gano)
            if ronda is not None:
                self.rivales_caidos += ronda[0] - (0 if gano else ronda[1])
                if ahora.razon == 4:  # cortada por tiempo: quién iba ganando
                    nuestras = int(ahora.vivo.sum())
                    self.vivas_al_corte += nuestras
                    self.rivales_al_corte += ronda[1]
                    self.cortes["ventaja" if nuestras > ronda[1] else
                                ("empate" if nuestras == ronda[1] else "desventaja")] += 1
            self._rondas_en_curso.pop(servidor, None)

    def ronda_cortada(self, servidor):
        """Un servidor se reinició a media ronda: esa ronda no cuenta."""
        self._rondas_en_curso.pop(servidor, None)

    def resumen(self):
        """Porcentajes y promedios de lo contado (claves en español, listas para una tabla)."""
        def pct(x, total):
            return round(100.0 * x / total, 1) if total else float("nan")

        muertes = sum(self.muertes.values())
        pisos = sum(self.pisos.values())
        r = {
            "rondas": self.rondas,
            "rondas_ganadas_pct": pct(self.ganadas, self.rondas),
            "rondas_perdidas_pct": pct(self.razones[2], self.rondas),
            "ronda_media_s": round(self.segundos_ronda / self.rondas, 1) if self.rondas else float("nan"),
            "fin_sin_motos_nuestras_pct": pct(self.razones[2], self.rondas),
            "fin_queda_un_equipo_pct": pct(self.razones[3], self.rondas),
            "fin_por_tiempo_pct": pct(self.razones[4], self.rondas),
            "fin_por_el_juego_pct": pct(self.razones[1], self.rondas),
            "corte_con_ventaja_pct": pct(self.cortes["ventaja"], sum(self.cortes.values())),
            "corte_empatado_pct": pct(self.cortes["empate"], sum(self.cortes.values())),
            "corte_con_desventaja_pct": pct(self.cortes["desventaja"], sum(self.cortes.values())),
            "nuestras_vivas_al_corte": (round(self.vivas_al_corte / sum(self.cortes.values()), 2)
                                        if self.cortes else float("nan")),
            "rivales_vivos_al_corte": (round(self.rivales_al_corte / sum(self.cortes.values()), 2)
                                       if self.cortes else float("nan")),
            "muertes": muertes,
            "muere_sola_pct": pct(self.muertes["sola"], muertes),
            "muere_por_enemigo_pct": pct(self.muertes["enemigo"], muertes),
            "muere_por_companero_pct": pct(self.muertes["compañero"], muertes),
            "rivales_caidos_por_ronda": round(self.rivales_caidos / self.rondas, 2) if self.rondas else float("nan"),
            "rivales_que_eliminamos_por_ronda": round(self.kills / self.rondas, 2) if self.rondas else float("nan"),
            "rivales_caidos_solos_por_ronda": (round(max(0, self.rivales_caidos - self.kills) / self.rondas, 2)
                                               if self.rondas else float("nan")),
            "companeros_eliminados_por_ronda": round(self.teamkills / self.rondas, 2) if self.rondas else float("nan"),
            "velocidad_media": round(self.suma_velocidad / self.pasos_vivos, 2) if self.pasos_vivos else float("nan"),
            "segundos_por_decision": (round(self.segundos_decisiones / self.decisiones, 3)
                                      if self.decisiones else float("nan")),
            "mayor_salto_s": round(self.mayor_salto, 2),
        }
        for nombre, n in zip(ACCIONES, self.acciones):
            r[f"accion_{nombre}_pct"] = pct(int(n), self.pasos_vivos)
        for piso in self.PISOS:
            r[f"{piso.replace(' ', '')}_pct"] = pct(self.pisos[piso], pisos)
        return r


try:
    from stable_baselines3.common.vec_env.base_vec_env import VecEnv as _BaseVecEnv
except ImportError:  # el script de velocidad no necesita Stable-Baselines3
    _BaseVecEnv = object


class TronVecEnv(_BaseVecEnv):
    """Entorno vectorizado para Stable-Baselines3: cada bot que maneja Python es un env.

    Todos comparten el mismo cerebro (la misma política). Con varios servidores, los
    bots de todos se juntan: servidores=2, agentes=3 da 6 envs, y los dos servidores
    simulan al mismo tiempo (en los dos núcleos de Colab).

    Un bot que muere termina su episodio; hasta que acaba la ronda sigue recibiendo
    ceros y recompensa 0 (lo que en multiagente se llama "black death"). Al terminar la
    ronda, todos los bots de ese servidor terminan su episodio y empieza la siguiente.

    Si un servidor se cuelga o se cae, guarda un diagnóstico (en carpeta_diagnosticos,
    archivos colgado_N.txt), arranca otro en su lugar y sigue; la ronda que iba se corta
    como si fuera por tiempo.
    """

    def __init__(self, build, src, servidores=1, agentes=3, recompensa=recompensa_basica, ajustes="",
                 espera_respuesta=60, carpeta_diagnosticos=None):
        if _BaseVecEnv is object:
            raise ImportError("TronVecEnv necesita stable-baselines3 (pip install stable-baselines3).")
        import gymnasium as gym

        self.agentes = agentes
        self.recompensa = recompensa
        self._nuevo_servidor = lambda: ServidorTron(build, src, agentes=agentes, ajustes=ajustes,
                                                    espera_respuesta=espera_respuesta)
        self.carpeta_diagnosticos = Path(carpeta_diagnosticos) if carpeta_diagnosticos else None
        self.reinicios = 0
        self.medidor = Medidor()
        self._seguidos = [0] * servidores  # reinicios seguidos sin un paso bueno en medio
        self.servidores = [self._nuevo_servidor() for _ in range(servidores)]
        self._pendiente = [None] * servidores
        self._acciones = None
        espacio_obs = gym.spaces.Box(low=-np.inf, high=np.inf, shape=(92,), dtype=np.float32)
        espacio_acc = gym.spaces.Discrete(NUM_ACCIONES)
        super().__init__(servidores * agentes, espacio_obs, espacio_acc)

    def _primer_estado(self, i):
        """Lleva al servidor i hasta el primer paso de una ronda."""
        try:
            s = self.servidores[i]
            e = self._pendiente[i]
            if e is None:
                e = s.recibir()
            while e.terminada:
                s.enviar(np.zeros(self.agentes, dtype=np.uint8))
                e = s.recibir()
        except ServidorCaido as error:
            return self._reiniciar(i, error)
        self._pendiente[i] = e
        return e

    def _reiniciar(self, i, error):
        """El servidor i se colgó o se cayó: guarda por qué, arranca otro y devuelve su primer estado."""
        s = self.servidores[i]
        self.reinicios += 1
        self._seguidos[i] += 1
        antes = self._pendiente[i]
        contexto = ""
        if antes is not None:
            contexto = (f"Último paso que mandó: ronda {antes.ronda}, {antes.tiempo:.1f} s de juego, "
                        f"motos de Python vivas {antes.vivo.tolist()}, acciones que le mandé "
                        f"{[ACCIONES[a] for a in self._acciones[i]] if self._acciones is not None else '-'}.")
        texto = s.diagnostico(str(error), contexto)
        donde = ""
        if self.carpeta_diagnosticos is not None:
            self.carpeta_diagnosticos.mkdir(parents=True, exist_ok=True)
            archivo = self.carpeta_diagnosticos / f"colgado_{time.strftime('%Y%m%d_%H%M%S')}_{self.reinicios}.txt"
            archivo.write_text(texto + "\n")
            donde = f" Detalles en {archivo}."
        else:
            print(texto, flush=True)
        print(f"    ¡Ojo! El servidor {i + 1} {error}; lo reinicio y sigo (reinicio número {self.reinicios}).{donde}",
              flush=True)
        s.matar()
        if self._seguidos[i] > 3:
            raise RuntimeError(f"El servidor {i + 1} se cuelga una y otra vez; paro para no girar en vano.")
        self.servidores[i] = self._nuevo_servidor()
        self._pendiente[i] = None
        return self._primer_estado(i)

    def reset(self):
        obs = [self._primer_estado(i).obs for i in range(len(self.servidores))]
        self.reset_infos = [{} for _ in range(self.num_envs)]
        return np.concatenate(obs).astype(np.float32)

    def step_async(self, actions):
        self._acciones = np.asarray(actions).reshape(len(self.servidores), self.agentes)

    def step_wait(self):
        a = self.agentes
        # primero se manda a todos, para que simulen al mismo tiempo
        for i, s in enumerate(self.servidores):
            s.enviar(self._acciones[i])
        obs, recompensas, dones, infos = [], [], [], []
        for i, s in enumerate(self.servidores):
            antes = self._pendiente[i]
            try:
                ahora = s.recibir()
            except ServidorCaido as error:
                # la ronda se corta como si fuera por tiempo: los vivos no "murieron"
                self.medidor.ronda_cortada(i)
                siguiente = self._reiniciar(i, error)
                info = [{"ronda": antes.ronda, "tiempo": antes.tiempo, "vivo": bool(antes.vivo[k]), "kills": 0,
                         "terminal_observation": antes.obs[k].astype(np.float32), "razon": "servidor reiniciado",
                         "gano": False, "TimeLimit.truncated": bool(antes.vivo[k])} for k in range(a)]
                obs.append(siguiente.obs)
                recompensas.append(np.zeros(a, dtype=np.float32))
                dones.append(np.ones(a, dtype=bool))
                infos.extend(info)
                continue
            self._seguidos[i] = 0
            self.medidor.paso(i, antes, ahora, self._acciones[i])
            r = self.recompensa(antes, ahora)
            hecho = np.zeros(a, dtype=bool)
            info = [{"ronda": ahora.ronda, "tiempo": ahora.tiempo, "vivo": bool(ahora.vivo[k]),
                     "kills": int(ahora.kills[k])} for k in range(a)]
            if ahora.terminada:
                hecho[:] = True
                # cortada por tiempo (4) o porque el juego terminó la ronda por su cuenta (1): no es
                # un final de verdad para los que seguían vivos
                cortada = ahora.razon in (1, 4)
                for k in range(a):
                    sigue = bool(cortada and antes.vivo[k] and not ahora.murio[k])
                    ultima = ahora.obs[k] if ahora.vivo[k] else antes.obs[k]
                    info[k]["terminal_observation"] = (ultima if sigue else ahora.obs[k]).astype(np.float32)
                    info[k]["razon"] = RAZONES.get(ahora.razon, str(ahora.razon))
                    info[k]["gano"] = bool(ahora.ganador >= 0 and ahora.equipo[k] == ahora.ganador)
                    info[k]["TimeLimit.truncated"] = sigue
                    info[k]["vivo"] = bool(ahora.vivo[k]) or sigue
                siguiente = self._primer_estado_tras(i)
                obs.append(siguiente.obs)
            else:
                murio = ahora.murio.astype(bool)
                hecho[murio] = True
                for k in np.flatnonzero(murio):
                    info[k]["terminal_observation"] = ahora.obs[k].astype(np.float32)
                    info[k]["TimeLimit.truncated"] = False
                self._pendiente[i] = ahora
                obs.append(ahora.obs)
            recompensas.append(r)
            dones.append(hecho)
            infos.extend(info)
        return (np.concatenate(obs).astype(np.float32), np.concatenate(recompensas).astype(np.float32),
                np.concatenate(dones), infos)

    def _primer_estado_tras(self, i):
        """Después de una ronda terminada: deja seguir al servidor y espera la ronda nueva."""
        s = self.servidores[i]
        try:
            s.enviar(np.zeros(self.agentes, dtype=np.uint8))
            e = s.recibir()
            while e.terminada:
                s.enviar(np.zeros(self.agentes, dtype=np.uint8))
                e = s.recibir()
        except ServidorCaido as error:
            return self._reiniciar(i, error)
        self._pendiente[i] = e
        return e

    def close(self):
        for s in self.servidores:
            s.cerrar()

    def get_attr(self, attr_name, indices=None):
        return [getattr(self, attr_name, None) for _ in self._get_indices(indices)]

    def set_attr(self, attr_name, value, indices=None):
        pass

    def env_method(self, method_name, *method_args, indices=None, **method_kwargs):
        return [None for _ in self._get_indices(indices)]

    def env_is_wrapped(self, wrapper_class, indices=None):
        return [False for _ in self._get_indices(indices)]
