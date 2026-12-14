#!/usr/bin/env python3
"""En qué se va la RAM de Armagetron 3D mientras corre.

Abre el juego, entra a una partida y en otra terminal corre:
    python3 memoria_armagetron.py          # busca el proceso solo
    python3 memoria_armagetron.py PID      # o dale el número de proceso

Lee /proc/PID/smaps y agrupa la memoria según quién la usa.
RSS: memoria física que ocupa cada grupo.
PSS: lo mismo, pero las librerías compartidas con otros programas solo
     cuentan su parte. Es la cifra más justa para comparar.
"""

import os
import re
import sys

JUEGO = "Ejecutable del juego"
VIDEO = "Driver de video / OpenGL"
HEAP = "Heap y anónima (juego + lo que reserva el driver)"
OTRAS = "Otras librerías (SDL, libc, libstdc++, X11...)"
RESTO = "Pila y otros"

GRUPOS = [
    (VIDEO, r"/dri/|gallium|libGL|libEGL|libOpenGL|libLLVM|nvidia|nouveau|libdrm|vulkan|i915|iris|crocus|radeon|amdgpu"),
    ("Sonido (SDL_mixer y audio)", r"SDL2?_mixer|libvorbis|libogg|pulse|pipewire|libasound|libFLAC|mpg123|libopus|modplug|fluidsynth|wavpack|libxmp|sndfile"),
    ("Fuente (FreeType / FTGL)", r"freetype|ftgl|harfbuzz"),
    ("Imágenes (SDL_image, png, jpeg)", r"SDL2?_image|libpng|libjpeg|libtiff|libwebp|libavif|libjxl"),
]
GRUPOS = [(nombre, re.compile(patron, re.I)) for nombre, patron in GRUPOS]


def buscar_pid():
    """El proceso del juego que más memoria usa (salta el script lanzador)."""
    candidatos = []
    yo = os.getpid()
    for entrada in os.listdir("/proc"):
        if not entrada.isdigit() or int(entrada) == yo:
            continue
        try:
            with open(f"/proc/{entrada}/cmdline", "rb") as f:
                cmd = f.read().replace(b"\0", b" ").decode(errors="replace").strip()
            with open(f"/proc/{entrada}/statm") as f:
                rss = int(f.read().split()[1])
        except (OSError, ValueError, IndexError):
            continue
        if "armagetronad" in cmd and "memoria_armagetron" not in cmd:
            candidatos.append((rss, int(entrada), cmd))
    if not candidatos:
        sys.exit("No encontré el juego corriendo. Ábrelo o pásame el PID.")
    candidatos.sort(reverse=True)
    return candidatos[0][1], candidatos[0][2]


def grupo_de(ruta, exe):
    if ruta == exe or ruta == exe + " (deleted)":
        return JUEGO
    if ruta in ("", "[heap]") or ruta.startswith("[anon"):
        return HEAP
    for nombre, patron in GRUPOS:
        if patron.search(ruta):
            return nombre
    if ".so" in ruta:
        return OTRAS
    return RESTO


def medir(pid):
    exe = os.path.realpath(f"/proc/{pid}/exe")
    totales = {}
    grupo = RESTO
    cabecera = re.compile(r"^[0-9a-f]+-[0-9a-f]+\s")
    with open(f"/proc/{pid}/smaps") as f:
        for linea in f:
            if cabecera.match(linea):
                partes = linea.split(None, 5)
                ruta = partes[5].strip() if len(partes) > 5 else ""
                grupo = grupo_de(ruta, exe)
                totales.setdefault(grupo, [0, 0])
            elif linea.startswith("Rss:"):
                totales[grupo][0] += int(linea.split()[1])
            elif linea.startswith("Pss:"):
                totales[grupo][1] += int(linea.split()[1])
    return totales


def main():
    if len(sys.argv) > 1:
        pid, cmd = int(sys.argv[1]), ""
    else:
        pid, cmd = buscar_pid()
    totales = medir(pid)
    rss = sum(v[0] for v in totales.values())
    pss = sum(v[1] for v in totales.values()) or 1

    print(f"Proceso {pid}  {cmd}\n")
    print(f"{'':52s} {'RSS':>10s} {'PSS':>10s}")
    for nombre, (r, p) in sorted(totales.items(), key=lambda kv: -kv[1][1]):
        print(f"{nombre:52s} {r / 1024:7.1f} MB {p / 1024:7.1f} MB  {100 * p / pss:3.0f}%")
    print(f"{'TOTAL':52s} {rss / 1024:7.1f} MB {pss / 1024:7.1f} MB")


if __name__ == "__main__":
    main()
