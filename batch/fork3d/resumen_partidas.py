#!/usr/bin/env python3
"""Resumen del diario de partidas de Armagetron 3D.

Lee los archivos partidas/AAAA-MM-DD.jsonl que escribe el juego (opción
"Guardar mis partidas") y muestra, por arena: rondas jugadas, tiempo promedio
por ronda y por partida, tiempo promedio vivo, porcentaje de victorias, y giros,
saltos, derrapes y frenadas por minuto, más velocidades.

Uso:
    resumen_partidas.py                 # busca la carpeta del juego sola
    resumen_partidas.py CARPETA_O_ARCHIVOS...
    resumen_partidas.py --jugador NOMBRE   # solo ese jugador (útil con bots)
"""

import argparse
import glob
import json
import os
import sys
from collections import defaultdict


def default_folders():
    data = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
    return [
        os.path.join(data, "armagetronad", "var", "partidas"),
        os.path.expanduser("~/.armagetronad/var/partidas"),
    ]


def find_files(paths):
    files = []
    for path in paths:
        if os.path.isdir(path):
            files += sorted(glob.glob(os.path.join(path, "*.jsonl")))
        elif os.path.isfile(path):
            files.append(path)
    return files


def read_events(files):
    for name in files:
        with open(name, encoding="utf-8", errors="replace") as f:
            for number, line in enumerate(f, 1):
                line = line.strip()
                if not line:
                    continue
                try:
                    yield json.loads(line)
                except json.JSONDecodeError:
                    print(f"aviso: línea {number} de {name} dañada, la salto", file=sys.stderr)


class Round:
    def __init__(self, header):
        self.header = header
        self.arena = header.get("arena", "?")
        self.match = (header.get("sesion"), header.get("partida"))
        self.me = set(header.get("yo") or [])
        self.duration = None
        self.won = None
        self.cut = False
        self.deaths = {}          # jugador -> evento muerte
        self.turns = defaultdict(int)
        self.drifts = defaultdict(int)
        self.jumps = defaultdict(int)
        self.brakes = defaultdict(int)
        self.speeds = defaultdict(list)
        self.lowest = defaultdict(lambda: 0.0)
        self.last_time = defaultdict(float)


def collect(events):
    rounds = []
    last = None
    for e in events:
        kind = e.get("t")
        if kind == "ronda":
            last = Round(e)
            rounds.append(last)
            continue
        if last is None:
            continue
        r = last
        player = e.get("jugador")
        time = e.get("tiempo") or 0.0
        if player:
            r.last_time[player] = max(r.last_time[player], time)
        if kind == "fin":
            r.duration = e.get("tiempo")
            r.won = e.get("gane")
            r.cut = bool(e.get("cortada"))
        elif kind == "muerte":
            r.deaths[player] = e
        elif kind == "giro":
            r.turns[player] += 1
            if e.get("derrape"):
                r.drifts[player] += 1
        elif kind == "salto":
            r.jumps[player] += 1
        elif kind == "freno" and e.get("on"):
            r.brakes[player] += 1
        elif kind == "foto":
            r.speeds[player].append(e.get("vel") or 0.0)
            r.lowest[player] = min(r.lowest[player], e.get("z") or 0.0)
    return rounds


def players_of(r, only):
    if only:
        return [only] if (only in r.last_time or only in r.deaths) else []
    if r.me:
        return [p for p in r.me]
    return sorted(set(r.last_time) | set(r.deaths))


def avg(values):
    values = [v for v in values if v is not None]
    return sum(values) / len(values) if values else None


def fmt(value, unit="", decimals=1):
    if value is None:
        return "-"
    return f"{value:.{decimals}f}{unit}"


def summarize(rounds, only):
    by_arena = defaultdict(list)
    for r in rounds:
        by_arena[r.arena].append(r)

    print(f"Rondas en el diario: {len(rounds)}\n")
    for arena, rs in sorted(by_arena.items()):
        finished = [r for r in rs if r.duration is not None and not r.cut]
        alive_times, turns, drifts, jumps, brakes, minutes = [], 0, 0, 0, 0, 0.0
        speeds, top, lowest, places, wins, played = [], 0.0, 0.0, [], 0, 0
        for r in rs:
            for p in players_of(r, only):
                played += 1
                death = r.deaths.get(p)
                alive = death["tiempo"] if death else (r.duration if r.duration is not None else r.last_time.get(p))
                if alive is not None:
                    alive_times.append(alive)
                    minutes += max(alive, 0) / 60.0
                if death:
                    places.append(death.get("lugar"))
                elif r.won:
                    places.append(1)
                if r.me and r.won:
                    wins += 1
                turns += r.turns[p]
                drifts += r.drifts[p]
                jumps += r.jumps[p]
                brakes += r.brakes[p]
                speeds += r.speeds[p]
                if r.speeds[p]:
                    top = max(top, max(r.speeds[p]))
                lowest = min(lowest, r.lowest[p])

        matches = defaultdict(float)
        for r in finished:
            matches[r.match] += r.duration

        per_min = lambda n: (n / minutes) if minutes > 0 else None
        print(f"== Arena: {arena}")
        print(f"   rondas: {len(rs)} (terminadas {len(finished)}), partidas: {len(matches)}")
        print(f"   tiempo promedio por ronda:   {fmt(avg([r.duration for r in finished]), ' s')}")
        print(f"   tiempo promedio por partida: {fmt(avg(list(matches.values())), ' s')}")
        print(f"   tiempo promedio vivo:        {fmt(avg(alive_times), ' s')}")
        if any(r.me for r in rs) and not only:
            print(f"   victorias: {wins} de {played} ({fmt(100.0 * wins / played if played else None, ' %', 0)})")
        print(f"   lugar promedio al morir:     {fmt(avg(places))}")
        print(f"   por minuto: giros {fmt(per_min(turns))}, saltos {fmt(per_min(jumps))}, "
              f"derrapes {fmt(per_min(drifts))}, frenadas {fmt(per_min(brakes))}")
        print(f"   velocidad: promedio {fmt(avg(speeds))}, máxima {fmt(top)}; "
              f"punto más bajo {fmt(lowest, '', 2)}")
        print()


def main():
    parser = argparse.ArgumentParser(description="Resumen del diario de partidas de Armagetron 3D")
    parser.add_argument("rutas", nargs="*", help="carpeta partidas o archivos .jsonl")
    parser.add_argument("--jugador", help="resumir solo este jugador (por ejemplo un bot)")
    args = parser.parse_args()

    files = find_files(args.rutas or default_folders())
    if not files:
        print("No encontré archivos de partidas. Pasa la carpeta como argumento, por ejemplo:")
        for folder in default_folders():
            print(f"   {sys.argv[0]} {folder}")
        return 1
    rounds = collect(read_events(files))
    summarize(rounds, args.jugador)
    return 0


if __name__ == "__main__":
    sys.exit(main())
