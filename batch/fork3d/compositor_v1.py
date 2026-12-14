"""Compositor de Markov para la música de Armagetron 3D, versión 1.

Se guarda para comparar: la versión actual, con reglas de composición, es compositor.py.

Junta dos cosas:

- De la canción hecha a mano del sintetizador (eSynthSong::Default), la forma:
  intro, secciones, batería de house, figuras de bajo, ritmo de los acordes,
  arpegio y redobles. Hay varias figuras escritas a mano de cada cosa y cada
  semilla elige las suyas.
- Del perfil de estilo (huella.py), la armonía: qué acorde sigue a cuál y
  cuántos compases dura cada uno. Una cadena de Markov va eligiendo los
  acordes con esas probabilidades.

La salida es una canción en el formato de texto que lee sintetizador_wav
(y que después leerá el juego).

Se usa desde el notebook batch/fork3d/compositor_colab.ipynb.
"""

import statistics

import numpy as np

NOTAS = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B']
GRADOS = ['I', 'bII', 'II', 'bIII', 'III', 'IV', '#IV', 'V', 'bVI', 'VI', 'bVII', 'VII']
CALIDADES = {
    '': (0, 4, 7),
    'm': (0, 3, 7),
    '7': (0, 4, 7, 10),
    'maj7': (0, 4, 7, 11),
    'm7': (0, 3, 7, 10),
}

COMPASES_INTRO = 4
COMPASES_FRASE = 8

# ---------------------------------------------------------------------------
# figuras escritas a mano (como en la canción del parche 0023)

# bajo: (dieciseisavo, semitonos sobre la raíz, duración, fuerza). Solo raíz, quinta y
# octava, para que sirvan igual sobre acordes mayores y menores
BAJOS = {
    'saltos de house': [(2, 0, 2, 1), (6, 0, 1, .85), (7, 12, 1, .7), (10, 0, 2, 1), (13, 7, 1, .65), (14, 12, 2, .85)],
    'saltos con quinta': [(2, 0, 2, 1), (4, 12, 1, .6), (6, 0, 2, .9), (9, 7, 1, .7), (10, 0, 2, 1), (14, 12, 1, .85),
                          (15, 7, 1, .6)],
    'octavas en corcheas': [(s, 12 if (s // 2) % 2 else 0, 1, .9 if s % 4 == 0 else .75) for s in range(0, 16, 2)],
    'pulso en semicorcheas': [(s, 0, 1, .95 if s % 4 == 0 else .6) for s in range(16)],
}

# acordes: (dieciseisavo, duración, fuerza)
ACORDES = {
    'síncopa de house': [(0, 3, 1), (3, 2, .8), (6, 3, .9), (10, 2, .8), (12, 3, .95)],
    'contratiempos': [(2, 1, .9), (6, 1, .85), (10, 1, .9), (14, 1, .85)],
    'dos por compás': [(0, 7, .9), (8, 7, .85)],
    'sostenidos': [(0, 16, .8)],
}

# arpegio: qué nota del acorde toca en cada dieciseisavo (una octava arriba)
ARPEGIOS = {
    'cruzado': [0, 2, 1, 3, 0, 2, 3, 1],
    'subiendo': [0, 1, 2, 3],
    'sube y baja': [0, 1, 2, 3, 2, 1],
    'pedal arriba': [0, 3, 2, 3, 1, 3, 2, 3],
}


# ---------------------------------------------------------------------------
# armonía

def leer_grado(texto):
    """'bVImaj7' -> (8, 'maj7'); 'iv7' -> (5, 'm7'); 'i' -> (0, 'm'). ValueError si no lo entiende."""
    sufijo = ''
    for s in ('maj7', '7'):
        if texto.endswith(s):
            sufijo = s
            texto = texto[:-len(s)]
            break
    accidente = texto[0] if texto[:1] in ('b', '#') else ''
    numeral = texto[len(accidente):]
    if not numeral:
        raise ValueError(texto)
    intervalo = GRADOS.index(accidente + numeral.upper())
    if numeral.islower():
        return intervalo, ('m7' if sufijo == '7' else 'm')
    return intervalo, sufijo


def _tonica_mayor(grado):
    intervalo, calidad = grado
    return intervalo == 0 and calidad in ('', '7', 'maj7')


def cadena(perfil, solo_menor=True, minimo=2, aventura=1.0):
    """Probabilidad de pasar de cada acorde a cada otro, con los cambios del perfil.
    Se ignoran los cambios que pasaron menos de 'minimo' veces (suelen ser errores de medición).
    aventura > 1 reparte más las probabilidades (más sorpresas); < 1 las concentra."""
    pesos = {}
    for clave, veces in perfil.get('cambios', {}).items():
        if veces < minimo:
            continue
        a, b = clave.split(' -> ')
        try:
            ga, gb = leer_grado(a), leer_grado(b)
        except ValueError:
            continue
        if solo_menor and (_tonica_mayor(ga) or _tonica_mayor(gb)):
            continue
        pesos.setdefault(a, {})[b] = float(veces) ** (1.0 / max(aventura, .1))
    return pesos


def duraciones(perfil):
    """Cuántos compases dura un acorde, con las probabilidades del perfil, pero solo 1, 2 o 4
    para que los cambios caigan bien en frases de 8 compases."""
    medidas = perfil.get('duracion_acordes_compases', {})
    pesos = {d: float(medidas.get(str(d), 0)) for d in (1, 2, 4)}
    if sum(pesos.values()) <= 0:
        pesos = {1: 1.0, 2: 2.0, 4: 1.0}
    return pesos


def _elegir(azar, pesos):
    opciones = list(pesos)
    p = np.array([pesos[o] for o in opciones], dtype=float)
    return opciones[int(azar.choice(len(opciones), p=p / p.sum()))]


def _tonica(perfil, pesos):
    """El acorde de partida: el acorde menor sobre la tónica más usado que tenga cambios."""
    for g in perfil.get('acordes_mas_usados', {}):
        try:
            intervalo, calidad = leer_grado(g)
        except ValueError:
            continue
        if intervalo == 0 and calidad in ('m', 'm7') and g in pesos:
            return g
    return max(pesos, key=lambda g: sum(pesos[g].values()))


def frase(azar, pesos, desde, volver_a, durs, compases=COMPASES_FRASE, max_distintos=4, intentos=400):
    """Una progresión de 'compases' compases que empieza en 'desde'. Se prefieren las que
    terminan en un acorde que suele ir a 'volver_a', así la frase cierra y regresa sola."""
    buenas, aceptables = [], []
    for _ in range(intentos):
        acordes, actual = [], desde
        while len(acordes) < compases:
            largo = min(_elegir(azar, durs), compases - len(acordes))
            acordes += [actual] * largo
            if len(acordes) >= compases:
                break
            siguientes = pesos.get(actual)
            if not siguientes:
                break
            actual = _elegir(azar, siguientes)
        if len(acordes) < compases or not 2 <= len(set(acordes)) <= max_distintos:
            continue
        if acordes[-1] != volver_a and volver_a in pesos.get(acordes[-1], {}):
            buenas.append(acordes)
            if len(buenas) >= 12:
                break
        else:
            aceptables.append(acordes)
    opciones = buenas or aceptables
    if not opciones:
        raise RuntimeError('no pude armar una frase con estos cambios de acorde')
    return opciones[int(azar.integers(len(opciones)))]


def _tempo(perfil):
    """Alrededor del tempo de las canciones con batería; si no sirve, 122."""
    tempos = [t for t in perfil.get('tempo_canciones_ritmo', []) if 100 <= t <= 135]
    return round(float(statistics.median(tempos)), 1) if tempos else 122.0


# ---------------------------------------------------------------------------
# la canción

EQUIVALENTES = {'Db': 'C#', 'D#': 'Eb', 'Gb': 'F#', 'G#': 'Ab', 'A#': 'Bb', 'Cb': 'B', 'Fb': 'E', 'E#': 'F', 'B#': 'C'}


def leer_tonalidad(texto):
    """'A', 'Am', 'a menor', 'G#'... -> número de nota (0 = C)."""
    nombre = texto.strip().replace(' menor', '').replace(' minor', '')
    if len(nombre) > 1 and nombre.endswith('m'):
        nombre = nombre[:-1]
    nombre = nombre[:1].upper() + nombre[1:]
    nombre = EQUIVALENTES.get(nombre, nombre)
    if nombre not in NOTAS:
        raise ValueError(f'no conozco la tonalidad "{texto}" (usa C, C#, D, Eb, E, F, F#, G, Ab, A, Bb o B)')
    return NOTAS.index(nombre)


def nombre_acorde(grado, tonica):
    intervalo, calidad = leer_grado(grado)
    return NOTAS[(tonica + intervalo) % 12] + calidad


def componer(perfil, semilla=1, tonalidad='auto', tempo='auto', solo_menor=True, aventura=1.0):
    """Compone una canción. Devuelve {'texto': canción para el sintetizador, 'resumen': datos}."""
    azar = np.random.default_rng(semilla)
    pesos = cadena(perfil, solo_menor, 2, aventura)
    if not pesos:
        raise RuntimeError('el perfil no trae suficientes cambios de acorde')
    durs = duraciones(perfil)

    inicio = _tonica(perfil, pesos)
    parte_a = frase(azar, pesos, inicio, inicio, durs)
    desde_b = _elegir(azar, pesos[inicio]) if inicio in pesos else inicio
    parte_b = frase(azar, pesos, desde_b, inicio, durs)

    tonica = int(azar.integers(12)) if tonalidad == 'auto' else leer_tonalidad(tonalidad)
    bpm = _tempo(perfil) if tempo == 'auto' else float(tempo)

    bajos = list(BAJOS)
    acordes = list(ACORDES)
    elegidos_bajo = [bajos[i] for i in azar.permutation(len(bajos))[:2]]
    # en las secciones los acordes no van sostenidos: esos quedan para la intro
    con_ritmo = [a for a in acordes if a != 'sostenidos']
    elegidos_acordes = [con_ritmo[i] for i in azar.permutation(len(con_ritmo))[:2]]
    arpegio = list(ARPEGIOS)[int(azar.integers(len(ARPEGIOS)))]

    resumen = {
        'semilla': semilla,
        'tonalidad': NOTAS[tonica] + ' menor',
        'tonica': tonica,
        'tempo': bpm,
        'aventura': aventura,
        'parte_a': parte_a,
        'parte_b': parte_b,
        'parte_a_acordes': [nombre_acorde(g, tonica) for g in parte_a],
        'parte_b_acordes': [nombre_acorde(g, tonica) for g in parte_b],
        'bajo': {'A': elegidos_bajo[0], 'B': elegidos_bajo[1]},
        'acordes': {'A': elegidos_acordes[0], 'B': elegidos_acordes[1]},
        'arpegio': arpegio,
        'compases': COMPASES_INTRO + 4 * COMPASES_FRASE,
    }
    return {'texto': _escribir(resumen), 'resumen': resumen}


def _escribir(r):
    """La canción en el formato del sintetizador: intro de 4 compases (acordes sostenidos y
    hi-hats; el bombo entra en el tercero) y luego A A B A, que se repite."""
    compases = [(g, 'intro', False) for g in r['parte_a'][:COMPASES_INTRO]]
    for seccion, progresion in (('A', r['parte_a']), ('A', r['parte_a']), ('B', r['parte_b']), ('A', r['parte_a'])):
        for i, g in enumerate(progresion):
            compases.append((g, seccion, i == len(progresion) - 1))

    lineas = [
        f"# compuesta con la semilla {r['semilla']}: {r['tonalidad']}, {r['tempo']} BPM",
        f"# A: {' '.join(r['parte_a_acordes'])}",
        f"# B: {' '.join(r['parte_b_acordes'])}",
        f"tempo {r['tempo']:.2f}",
        f'pasos {len(compases) * 16}',
        f'loop {COMPASES_INTRO * 16}',
        '# paso pista duracion fuerza notas...',
    ]

    def nota(paso, pista, largo, fuerza, notas=()):
        extra = ''.join(f' {n}' for n in notas)
        lineas.append(f'{paso} {pista} {largo} {fuerza:.2f}{extra}')

    orden = ARPEGIOS[r['arpegio']]
    for c, (g, seccion, relleno) in enumerate(compases):
        base = c * 16
        intervalo, calidad = leer_grado(g)
        raiz = (r['tonica'] + intervalo) % 12
        notas_acorde = sorted(55 + (raiz + i - 55) % 12 for i in CALIDADES[calidad])
        raiz_bajo = 36 + (raiz - 36) % 12
        intro = seccion == 'intro'

        # bombo en cada tiempo; al final de cada frase deja lugar al redoble
        if not intro or c >= 2:
            for tiempo in range(4):
                if not (relleno and tiempo == 3):
                    nota(base + tiempo * 4, 'bombo', 1, 1)

        # clap en 2 y 4, redoble al final de cada frase
        if not intro:
            nota(base + 4, 'clap', 1, .9)
            if relleno:
                for i, fuerza in enumerate((.45, .6, .75, .95)):
                    nota(base + 12 + i, 'clap', 1, fuerza)
            else:
                nota(base + 12, 'clap', 1, .9)

        # hi-hats abiertos entre tiempos; cerrados suaves en las otras semicorcheas
        for s in range(16):
            if s % 4 == 2:
                nota(base + s, 'hihat_abierto', 1, .7)
            elif s % 2 == 1 and not intro:
                nota(base + s, 'hihat', 1, .3)

        # bajo
        if not intro:
            for s, salto, largo, fuerza in BAJOS[r['bajo']['B' if seccion == 'B' else 'A']]:
                nota(base + s, 'bajo', largo, fuerza, [raiz_bajo + salto])

        # acordes
        figura = ACORDES['sostenidos'] if intro else ACORDES[r['acordes']['B' if seccion == 'B' else 'A']]
        for s, largo, fuerza in figura:
            nota(base + s, 'acorde', largo, fuerza * (.8 if intro else 1), notas_acorde)

        # arpegio (se oye según la intensidad de la partida)
        if not intro:
            for s in range(16):
                n = notas_acorde[orden[s % len(orden)] % len(notas_acorde)] + 12
                nota(base + s, 'arpegio', 1, .8 if s % 4 == 0 else .55, [n])

    return '\n'.join(lineas) + '\n'


def describir(r):
    """Texto corto para mostrar una canción compuesta."""
    return '\n'.join([
        f"{r['tonalidad']}, {r['tempo']} BPM, {r['compases']} compases (intro de {COMPASES_INTRO} y luego A A B A en loop)",
        f"  A: {' '.join(r['parte_a_acordes'])}   ({' '.join(r['parte_a'])})",
        f"  B: {' '.join(r['parte_b_acordes'])}   ({' '.join(r['parte_b'])})",
        f"  bajo: A '{r['bajo']['A']}', B '{r['bajo']['B']}' | acordes: A '{r['acordes']['A']}', B '{r['acordes']['B']}'"
        f" | arpegio '{r['arpegio']}'",
    ])
