"""Compositor de Markov para la música de Armagetron 3D, versión 2: Markov más reglas.

Igual que la v1 (compositor_v1.py), la armonía sale de una cadena de Markov con
los cambios de acorde del perfil de estilo (huella.py), y la batería, el bajo y
los acordes, de figuras escritas a mano. La v2 le agrega reglas de composición
en dos capas:

- Reglas duras: lo que nunca puede pasar, por ejemplo una nota que no es del
  acorde en un tiempo fuerte. Una candidata que rompe una se tira.
- Reglas blandas, el "crítico": le ponen puntos a cada candidata. El compositor
  genera muchas y se queda con la que más puntos saca (generar y evaluar).

Las reglas nuevas, por capa:

- Melodía. La parte A tiene forma de oración (Schoenberg): una idea de dos
  compases, la misma idea sobre los acordes que siguen, pedazos de la idea que
  suben en secuencia y una cadencia que baja por grados. La B tiene forma de
  período: una pregunta que se queda abierta y una respuesta que cierra en la
  tónica. En los tiempos fuertes solo van notas del acorde, las demás llegan o
  salen por grado, los saltos grandes se rellenan (Narmour), hay un solo punto
  más alto por frase y nada de quintas ni octavas paralelas con el bajo (Fux).
- Acordes: cada acorde en la posición que menos mueve las voces (Tymoczko), y la
  cadena prefiere los cambios neorriemannianos P, L y R, que mueven una sola nota
  y dan el color de las bandas sonoras.
- Ritmo: ritmos euclidianos (Toussaint) para los acordes, el arpegio y la
  percusión, swing y una medida de síncopa (Longuet-Higgins y Lee).
- Forma: una curva de energía decide qué pistas suenan en cada momento (el
  arreglo sustractivo del house), con barridos de filtro, subidas y platillos.
- Crítico de la canción: tensión que sube y se resuelve en cada frase (como el
  modelo de Farbood), ni mucha ni poca repetición (la U invertida de Berlyne) y
  una sorpresa medida con lo que el oído espera (como IDyOM).

La salida es una canción en el formato de texto que lee sintetizador_wav (y que
después leerá el juego). Se usa desde batch/fork3d/compositor_colab.ipynb.
"""

import bisect
import math
import statistics
from collections import Counter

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
MENOR_NATURAL = (0, 2, 3, 5, 7, 8, 10)
EQUIVALENTES = {'Db': 'C#', 'D#': 'Eb', 'Gb': 'F#', 'G#': 'Ab', 'A#': 'Bb', 'Cb': 'B', 'Fb': 'E', 'E#': 'F', 'B#': 'C'}

# reglas que se pueden apagar para oír qué hace cada una
REGLAS = {
    'melodia': 'la misma canción sin la melodía',
    'voces': 'los acordes en la posición fija de la v1, sin conducción de voces',
    'cine': 'la cadena sin preferir los cambios P, L y R (sale otra progresión)',
    'energia': 'todas las pistas todo el tiempo, sin barridos de filtro, subidas ni platillos',
    'swing': 'las semicorcheas derechas, sin swing',
    'critico': 'la primera candidata que pasa las reglas duras, sin buscar la mejor (sale otra canción)',
}

# ---------------------------------------------------------------------------
# la forma

# sección, compases, progresión que usa, energía al empezar y al terminar (0 a 1)
FORMA = [
    ('intro', 8, 'A', .2, .6),
    ('A', 8, 'A', .75, .75),
    ('A2', 8, 'A', .9, .9),
    ('B', 8, 'B', .35, .6),
    ('A3', 8, 'A', 1.0, 1.0),
]
COMPASES_INTRO = FORMA[0][1]
COMPASES = sum(seccion[1] for seccion in FORMA)
COMPASES_FRASE = 8

# Las capas entran en este orden hasta gastar la energía del momento, y cada una
# "cuesta" lo que dice su número. Es el arreglo sustractivo del house: el loop
# completo existe siempre y la energía decide cuánto se oye. La energía cambia
# cada dos compases, así que algo entra o sale cada dos compases como mucho.
CAPAS = {
    'intro': [('acordes', .1), ('hihat_abierto', .1), ('bombo', .2), ('clap', .1), ('bajo', .1), ('hihat', .05)],
    'A': [('acordes', .1), ('bombo', .15), ('bajo', .15), ('hihat_abierto', .05), ('clap', .1), ('melodia', .1),
          ('hihat', .05), ('arpegio', .15), ('percusion', .1), ('melodia_doble', .05)],
    'B': [('acordes', .1), ('melodia', .1), ('hihat_abierto', .1), ('arpegio', .15), ('clap', .1), ('hihat', .05),
          ('bombo', .2), ('bajo', .2)],
}


def tipo_de_seccion(seccion):
    return 'intro' if seccion == 'intro' else ('B' if seccion == 'B' else 'A')


def energia_del_compas(e0, e1, compas, compases):
    pares = max(1, compases // 2)
    if pares == 1:
        return e0
    return e0 + (e1 - e0) * (compas // 2) / (pares - 1)


def capas_con_energia(tipo, energia):
    activas, gastado = set(), 0.0
    for nombre, costo in CAPAS[tipo]:
        gastado += costo
        if gastado > energia + 1e-6:
            break
        activas.add(nombre)
    return activas


# ---------------------------------------------------------------------------
# ritmos

def euclides(golpes, pasos=16, girar=0):
    """Las posiciones de 'golpes' notas repartidas lo más parejo posible en 'pasos' (ritmo
    euclidiano), giradas 'girar' pasos. euclides(3, 8) es el tresillo: 0, 3, 6."""
    golpes = max(0, min(golpes, pasos))
    return sorted(((-(-j * pasos // golpes)) + girar) % pasos for j in range(golpes))


def _figura_euclidiana(golpes, largo_max=3):
    posiciones = euclides(golpes)
    figura = []
    for i, p in enumerate(posiciones):
        siguiente = posiciones[i + 1] if i + 1 < len(posiciones) else 16 + posiciones[0]
        figura.append((p, max(1, min(siguiente - p, largo_max)), 1 if p % 4 == 0 else .85))
    return figura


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
    'tresillo doble (euclidiano 6 de 16)': _figura_euclidiana(6),
    'euclidiano 5 de 16': _figura_euclidiana(5),
    'euclidiano 7 de 16': _figura_euclidiana(7),
    'sostenidos': [(0, 16, .8)],
}

# arpegio: qué nota del acorde toca en cada dieciseisavo (una octava arriba)...
ARPEGIOS = {
    'cruzado': [0, 2, 1, 3, 0, 2, 3, 1],
    'subiendo': [0, 1, 2, 3],
    'sube y baja': [0, 1, 2, 3, 2, 1],
    'pedal arriba': [0, 3, 2, 3, 1, 3, 2, 3],
}
# ...y en cuáles dieciseisavos suena
MASCARAS_ARPEGIO = {
    'todas las semicorcheas': list(range(16)),
    'euclidiana 12 de 16': euclides(12),
    'euclidiana 11 de 16': euclides(11),
    'euclidiana 9 de 16': euclides(9),
}

# hi-hats cerrados; los abiertos van siempre entre los tiempos (2, 6, 10, 14)
HIHATS = {
    'semicorcheas impares': [1, 3, 5, 7, 9, 11, 13, 15],
    'euclidiano 12 de 16': [s for s in euclides(12) if s % 4 != 2],
    'euclidiano 10 de 16': [s for s in euclides(10, 16, 1) if s % 4 != 2],
}

# ritmo del compás que lleva a la última nota de la parte A
CADENCIAS = [(0, 4, 8, 12), (0, 3, 6, 10), (0, 6, 8, 12), (2, 4, 8, 12), (0, 4, 10)]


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


# Transformaciones neorriemannianas: cada una cambia una sola nota de la tríada.
# P (paralela): La menor <-> La mayor. R (relativa): La menor <-> Do mayor.
# L (Leittonwechsel): La menor <-> Fa mayor.
def _triada(grado):
    intervalo, calidad = leer_grado(grado)
    return intervalo, calidad in ('', '7', 'maj7')


def _P(t):
    return t[0], not t[1]


def _R(t):
    return ((t[0] + 9) % 12, False) if t[1] else ((t[0] + 3) % 12, True)


def _L(t):
    return ((t[0] + 4) % 12, False) if t[1] else ((t[0] + 8) % 12, True)


TRANSFORMACIONES = {'P': _P, 'L': _L, 'R': _R}


def relacion_neorriemanniana(a, b):
    """'P', 'L' o 'R' si de a a b cambia una sola nota; dos letras ('PL'...) si hacen falta dos
    pasos, como en los cambios de mediante cromática de las bandas sonoras; '' si es el mismo
    acorde; None si no hay relación cercana."""
    try:
        ta, tb = _triada(a), _triada(b)
    except ValueError:
        return None
    if ta == tb:
        return ''
    for nombre, f in TRANSFORMACIONES.items():
        if f(ta) == tb:
            return nombre
    for n1, f1 in TRANSFORMACIONES.items():
        for n2, f2 in TRANSFORMACIONES.items():
            if n1 != n2 and f2(f1(ta)) == tb:
                return n1 + n2
    return None


def cadena(perfil, solo_menor=True, minimo=2, aventura=1.0, cine=1.0):
    """Probabilidad de pasar de cada acorde a cada otro, con los cambios del perfil.
    Se ignoran los cambios que pasaron menos de 'minimo' veces (suelen ser errores de medición).
    aventura > 1 reparte más las probabilidades (más sorpresas); < 1 las concentra.
    cine > 0 le da más peso a los cambios P, L y R (0 = como la v1)."""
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
        peso = float(veces) ** (1.0 / max(aventura, .1))
        relacion = relacion_neorriemanniana(a, b)
        if relacion and len(relacion) == 1:
            peso *= 1 + .8 * cine
        elif relacion:
            peso *= 1 + .3 * cine
        pesos.setdefault(a, {})[b] = peso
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


def nombre_nota(n):
    return f'{NOTAS[n % 12]}{n // 12 - 1}'


def escala_local(tonica, acorde):
    """Las notas que se pueden usar sobre un acorde: la escala menor natural de la tonalidad,
    con las notas del acorde que no están en ella en lugar de su vecina. Sobre V sale la menor
    armónica, sobre bII la frigia, etcétera. La tónica nunca se quita."""
    escala = {(tonica + i) % 12 for i in MENOR_NATURAL}
    for c in sorted(acorde):
        if c in escala:
            continue
        abajo, arriba = (c - 1) % 12, (c + 1) % 12
        if abajo in escala and abajo != tonica and abajo not in acorde:
            escala.discard(abajo)
        elif arriba in escala and arriba != tonica and arriba not in acorde:
            escala.discard(arriba)
        escala.add(c)
    return escala


class Armonia:
    """Lo que hace falta saber de un compás para escribir encima: el acorde, su escala y el bajo."""

    def __init__(self, tonica, grado):
        intervalo, calidad = leer_grado(grado)
        self.grado = grado
        self.raiz = (tonica + intervalo) % 12
        self.calidad = calidad
        self.notas = {(self.raiz + i) % 12 for i in CALIDADES[calidad]}
        self.escala = escala_local(tonica, self.notas)
        self.bajo = 36 + (self.raiz - 36) % 12


def _por_paso(armonias):
    return lambda paso: armonias[min(max(paso, 0) // 16, len(armonias) - 1)]


# ---------------------------------------------------------------------------
# conducción de voces

def _posiciones(notas_acorde, bajo=52, alto=71):
    """Todas las posiciones cerradas del acorde (cada inversión) con la nota de abajo entre
    'bajo' y 'bajo' + 11 y la de arriba hasta 'alto'."""
    orden = sorted(notas_acorde)
    res = []
    for i in range(len(orden)):
        giro = orden[i:] + orden[:i]
        for primera in range(bajo, bajo + 12):
            if primera % 12 != giro[0]:
                continue
            notas = [primera]
            for pc in giro[1:]:
                notas.append(notas[-1] + ((pc - notas[-1]) % 12 or 12))
            if notas[-1] <= alto:
                res.append(notas)
    return res


def _distancia_voces(a, b):
    """Cuánto se mueven las voces de a a b: cada nota hasta la más cercana del otro acorde."""
    ida = sum(min(abs(x - y) for y in a) for x in b)
    vuelta = sum(min(abs(x - y) for y in b) for x in a)
    return (ida + vuelta) / 2


def conducir_voces(acordes):
    """Para cada acorde (conjunto de notas), la posición que menos se mueve desde la anterior,
    sin alejarse mucho del centro del registro."""
    res, anterior = [], None
    for notas in acordes:
        opciones = _posiciones(notas)
        previa = anterior

        def costo(v):
            centro = abs(sum(v) / len(v) - 62)
            return (_distancia_voces(previa, v) if previa else 0) + .3 * centro

        anterior = min(opciones, key=costo)
        res.append(anterior)
    return res


# ---------------------------------------------------------------------------
# melodía: herramientas

def registro_melodia(tonica):
    """De dónde a dónde va la melodía: la tónica entre E4 y D#5, y de ahí una cuarta abajo
    y una octava arriba."""
    t = 64 + (tonica - 64) % 12
    return t - 5, t + 12


def mover(nota, pasos, escala):
    """Sube (o baja, si 'pasos' es negativo) tantas notas de la escala desde 'nota'."""
    n = nota
    direccion = 1 if pasos > 0 else -1
    for _ in range(abs(pasos)):
        n += direccion
        while n % 12 not in escala:
            n += direccion
    return n


def pasos_entre(a, b, escala):
    """Cuántas notas de la escala hay de a a b, con signo."""
    if a == b:
        return 0
    direccion = 1 if b > a else -1
    return direccion * sum(1 for n in range(a + direccion, b + direccion, direccion) if n % 12 in escala)


def de_la_escala(nota, escala, direccion=1):
    """La nota misma si está en la escala; si no, la vecina de la escala hacia 'direccion'."""
    if nota % 12 in escala:
        return nota
    return mover(nota, 1 if direccion >= 0 else -1, escala)


def del_acorde(nota, acorde, direccion=0):
    """La nota del acorde más cercana. Con 'direccion' (su signo), en un empate gana la que va hacia allá."""
    mejor = None
    for n in range(nota - 7, nota + 8):
        if n % 12 not in acorde:
            continue
        d = abs(n - nota) + (.5 if direccion and (n - nota) * direccion < 0 else 0)
        if mejor is None or d < mejor[0]:
            mejor = (d, n)
    return mejor[1]


def _en_rango(nota, rango):
    bajo, alto = rango
    while nota > alto:
        nota -= 12
    while nota < bajo:
        nota += 12
    return nota


def es_fuerte(paso, largo):
    """Un tiempo fuerte: cae en un tiempo del compás o es una nota larga."""
    return paso % 4 == 0 or largo >= 3


def nota_de_llegada(tonica, armonia):
    """Dónde cierra una frase: la tónica si está en el acorde; si no, la nota del acorde más
    cercana a la tónica (si empatan, la de abajo, que suena a sensible)."""
    if tonica in armonia.notas:
        return tonica
    return min(armonia.notas, key=lambda pc: (min((pc - tonica) % 12, (tonica - pc) % 12),
                                              (pc - tonica) % 12 < 6))


def _ritmo(azar, golpes, primero_antes_de=4):
    """Un compás de ritmo: 'golpes' notas con un ritmo euclidiano girado al azar, con la primera
    nota cerca del principio."""
    for _ in range(16):
        posiciones = euclides(golpes, 16, int(azar.integers(16)))
        if posiciones and posiciones[0] < primero_antes_de:
            return posiciones
    return euclides(golpes)


def _con_largos(ataques, fin, largo_max, largas=()):
    """(paso, largo) para cada ataque. Las notas rápidas van ligadas; las demás dejan un respiro
    y duran hasta 'largo_max', salvo las de 'largas' (fines de idea), que se sostienen."""
    res = []
    for i, p in enumerate(ataques):
        siguiente = ataques[i + 1] if i + 1 < len(ataques) else fin
        hueco = siguiente - p
        if hueco <= 2:
            largo = hueco
        elif i in largas:
            largo = hueco - 2 if hueco > 6 else hueco - 1
        else:
            largo = min(hueco - 1, largo_max)
        res.append((p, max(1, largo)))
    return res


# saltos en pasos de escala y qué tan seguido salen: casi siempre por grado
SALTOS = [0, 1, -1, 2, -2, 3, -3, 4, -4]
_SALTOS_ACUMULADOS = list(np.cumsum([.1, .22, .22, .13, .13, .07, .07, .03, .03]))


def _sortear_salto(azar):
    i = bisect.bisect_right(_SALTOS_ACUMULADOS, azar.random())
    return SALTOS[min(i, len(SALTOS) - 1)]


def _salto_valido(a, b, armonia, salto_previo=0):
    """Las reglas de cada paso de la melodía."""
    d = b - a
    if abs(d) > 12 or abs(d) == 6:  # más de una octava, o tritono
        return False
    if abs(d) == 3 and abs(pasos_entre(a, b, armonia.escala)) == 1:  # segunda aumentada
        return False
    if b % 12 not in armonia.notas and abs(d) > 2:  # una nota de adorno llega por grado
        return False
    if abs(salto_previo) >= 5 and not (d * salto_previo < 0 and abs(d) <= 3):  # el salto se rellena
        return False
    return True


def _siguiente(azar, actual, salto_previo, armonia, fuerte, rango):
    bajo, alto = rango
    for intento in range(12):
        if abs(salto_previo) >= 5:
            k = (-1 if salto_previo > 0 else 1) * (1 + intento % 2)
        else:
            k = _sortear_salto(azar)
        n = mover(actual, k, armonia.escala) if k else de_la_escala(actual, armonia.escala)
        if fuerte:
            n = del_acorde(n, armonia.notas, k)
        if bajo <= n <= alto and _salto_valido(actual, n, armonia, salto_previo):
            return n
    return _en_rango(del_acorde(actual, armonia.notas), rango)


def _paseo(azar, ataques, armonia_en, rango, inicio=None, previa=None):
    """Alturas nuevas para unos ataques (paso, largo): casi siempre por grado, notas del acorde
    en los tiempos fuertes y cada salto grande rellenado en la dirección contraria. Empieza en
    'inicio', o sigue desde 'previa'."""
    notas = []
    actual, salto_previo = previa, 0
    for paso, largo in ataques:
        armonia = armonia_en(paso)
        fuerte = es_fuerte(paso, largo)
        if actual is None:
            n = del_acorde(inicio, armonia.notas) if fuerte else de_la_escala(inicio, armonia.escala)
            n = _en_rango(n, rango)
        else:
            n = _siguiente(azar, actual, salto_previo, armonia, fuerte, rango)
            salto_previo = n - actual
        notas.append(n)
        actual = n
    return notas


def _reubicar(origen, ataques_origen, ataques, armonia_en, rango, subir=0):
    """La misma figura (mismos pasos de escala entre nota y nota) sobre otros ataques y otra
    armonía, empezando 'subir' grados más arriba. Los tiempos fuertes se acomodan al acorde."""
    notas = []
    for i, (paso, largo) in enumerate(ataques):
        armonia = armonia_en(paso)
        if i == 0:
            k = subir
            n = mover(origen[0], subir, armonia.escala) if subir else de_la_escala(origen[0], armonia.escala)
        else:
            k = pasos_entre(origen[i - 1], origen[i], armonia_en(ataques_origen[i][0]).escala)
            n = mover(notas[-1], k, armonia.escala) if k else de_la_escala(notas[-1], armonia.escala)
        if es_fuerte(paso, largo):
            n = del_acorde(n, armonia.notas, k)
        notas.append(_en_rango(n, rango))
    return notas


def _cadencia(previa, ataques, armonia_en, rango, pc_meta):
    """Baja (o sube) por grados desde 'previa' hasta la nota de llegada, que va en el último ataque."""
    bajo, alto = rango
    candidatas = [n for n in range(bajo, alto + 1) if n % 12 == pc_meta]
    meta = min(candidatas, key=lambda n: abs(n - (previa - 3)))
    total = pasos_entre(previa, meta, armonia_en(ataques[-1][0]).escala)
    notas = []
    antes = len(ataques) - 1
    for j, (paso, largo) in enumerate(ataques[:-1]):
        armonia = armonia_en(paso)
        if total:
            k = round((j + 1) * total / (antes + 1))
        else:
            k = 1 if j % 2 == 0 else 0  # ya está en la meta: una bordadura, sube y vuelve
        n = mover(previa, k, armonia.escala) if k else de_la_escala(previa, armonia.escala)
        if es_fuerte(paso, largo):
            n = del_acorde(n, armonia.notas, total or 1)
        notas.append(_en_rango(n, rango))
    notas.append(meta)
    return notas


# ---------------------------------------------------------------------------
# melodía: las dos formas

def _melodia_oracion(azar, armonias, rango, tonica):
    """8 compases con forma de oración: idea (1-2), la idea otra vez (3-4), fragmentos de la
    idea que suben en secuencia (5-6) y cadencia (7-8)."""
    bajo, _ = rango
    armonia_en = _por_paso(armonias)

    r1 = _ritmo(azar, int(azar.integers(3, 7)))
    r2 = [16 + p for p in _ritmo(azar, int(azar.integers(2, 4)))]
    motivo = r1 + r2
    if azar.random() < .55:
        fragmentos, fuente, inicios = 'de un compás', list(r1), (64, 80)
    else:
        mitad = [p for p in r1 if p < 8]
        fuente = mitad if len(mitad) >= 2 else sorted({p // 2 for p in r1})
        fragmentos, inicios = 'de medio compás', (64, 72, 80, 88)
    cadencia = CADENCIAS[int(azar.integers(len(CADENCIAS)))]
    ataques = (motivo + [32 + p for p in motivo] + [i + p for i in inicios for p in fuente]
               + [96 + p for p in cadencia] + [112])
    n = len(motivo)
    con_largo = _con_largos(ataques, 128, int(azar.choice([2, 3, 4])), {n - 1, 2 * n - 1, len(ataques) - 1})

    opciones = [x for x in range(bajo + 3, bajo + 11) if x % 12 in armonias[0].notas]
    idea = _paseo(azar, con_largo[:n], armonia_en, rango, inicio=int(azar.choice(opciones)))
    subir = int(azar.choice([0, 0, 1]))
    copia = _reubicar(idea, con_largo[:n], con_largo[n:2 * n], armonia_en, rango, subir)

    k = len(fuente)
    secuencia = 1 if len(inicios) == 4 else int(azar.choice([1, 2]))
    pedazos, pos = [], 2 * n
    for j in range(len(inicios)):
        pedazos += _reubicar(idea[:k], con_largo[:k], con_largo[pos:pos + k], armonia_en, rango, secuencia * j)
        pos += k

    meta = nota_de_llegada(tonica, armonias[-1])
    final = _cadencia(pedazos[-1], con_largo[pos:], armonia_en, rango, meta)

    alturas = idea + copia + pedazos + final
    notas = [(p, largo, h) for (p, largo), h in zip(con_largo, alturas)]
    plan = {
        'forma': 'oración',
        'idea': f'{len(r1)}+{len(r2)} notas',
        'repetición': 'igual' if subir == 0 else 'un grado más arriba',
        'fragmentos': fragmentos,
        'cierra en': NOTAS[meta],
    }
    return notas, plan


def _melodia_periodo(azar, armonias, rango, tonica):
    """8 compases con forma de período: pregunta (idea, continuación y una nota larga que se
    queda abierta) y respuesta (la idea otra vez y una cadencia a la tónica). Más lenta y más
    grave que la A."""
    bajo, alto = rango
    rango_b = (bajo, alto - 3)
    armonia_en = _por_paso(armonias)

    r1 = _ritmo(azar, int(azar.integers(2, 4)))
    r2 = [16 + p for p in _ritmo(azar, int(azar.integers(1, 3)))]
    r3 = [32 + p for p in _ritmo(azar, int(azar.integers(2, 4)))]
    r7 = [96 + p for p in _ritmo(azar, int(azar.integers(2, 4)))]
    idea_ritmo = r1 + r2
    ataques = idea_ritmo + r3 + [48] + [64 + p for p in idea_ritmo] + r7 + [112]
    n = len(idea_ritmo)
    i_pregunta = n + len(r3)
    largas = {n - 1, i_pregunta, i_pregunta + n, len(ataques) - 1}
    con_largo = _con_largos(ataques, 128, int(azar.choice([3, 4, 6])), largas)

    opciones = [x for x in range(bajo, bajo + 8) if x % 12 in armonias[0].notas]
    idea = _paseo(azar, con_largo[:n], armonia_en, rango_b, inicio=int(azar.choice(opciones)))
    sigue = _paseo(azar, con_largo[n:i_pregunta], armonia_en, rango_b, previa=idea[-1])

    # la pregunta: una nota del acorde que no es la tónica, cerca de donde iba la melodía
    cuarto = armonias[3]
    previa = sigue[-1]
    opciones = [x for x in range(previa - 5, previa + 6)
                if x % 12 in cuarto.notas and x % 12 != tonica and rango_b[0] <= x <= rango_b[1]]
    pregunta = min(opciones, key=lambda x: (abs(x - previa), x)) if opciones else \
        _en_rango(del_acorde(previa, cuarto.notas), rango_b)

    inicio_respuesta = i_pregunta + 1
    respuesta = _reubicar(idea, con_largo[:n], con_largo[inicio_respuesta:inicio_respuesta + n],
                          armonia_en, rango_b)
    meta = nota_de_llegada(tonica, armonias[-1])
    final = _cadencia(respuesta[-1], con_largo[inicio_respuesta + n:], armonia_en, rango_b, meta)

    alturas = idea + sigue + [pregunta] + respuesta + final
    notas = [(p, largo, h) for (p, largo), h in zip(con_largo, alturas)]
    plan = {'forma': 'período', 'pregunta en': NOTAS[pregunta % 12], 'cierra en': NOTAS[meta]}
    return notas, plan


def adornar(notas, armonias, cantidad, azar):
    """Notas de paso: donde la melodía salta una tercera y hay tiempo, mete la nota de en medio
    en el contratiempo justo antes. Es la variación de las A que se repiten."""
    res = list(notas)
    lugares = [i for i in range(len(res) - 1)
               if 3 <= abs(res[i + 1][2] - res[i][2]) <= 4
               and res[i + 1][0] - res[i][0] >= 3 and (res[i + 1][0] - 1) % 4 != 0]
    if not lugares:
        return res
    elegidos = sorted(int(x) for x in azar.choice(lugares, size=min(cantidad, len(lugares)), replace=False))
    for i in reversed(elegidos):
        paso, largo, altura = res[i]
        paso2, _, altura2 = res[i + 1]
        armonia = armonias[min((paso2 - 1) // 16, len(armonias) - 1)]
        medio = mover(altura, 1 if altura2 > altura else -1, armonia.escala)
        if not min(altura, altura2) < medio < max(altura, altura2):
            continue
        res[i] = (paso, max(1, min(largo, paso2 - 1 - paso)), altura)
        res.insert(i + 1, (paso2 - 1, 1, medio))
    return res


# ---------------------------------------------------------------------------
# reglas duras

def _sonando_al_empezar(notas, compases):
    """La nota de la melodía que suena en el primer tiempo de cada compás (None si no hay)."""
    res = []
    for c in range(compases):
        t = c * 16
        sonando = [n for paso, largo, n in notas if paso <= t < paso + largo or t <= paso < t + 4]
        res.append(sonando[0] if sonando else None)
    return res


def _paralelas(notas, armonias):
    """Quintas u octavas paralelas entre la melodía y el bajo, de un compás al siguiente."""
    sonando = _sonando_al_empezar(notas, len(armonias))
    for c in range(1, len(armonias)):
        m1, m2 = sonando[c - 1], sonando[c]
        b1, b2 = armonias[c - 1].bajo, armonias[c].bajo
        if m1 is None or m2 is None or m1 == m2 or b1 == b2:
            continue
        i1, i2 = (m1 - b1) % 12, (m2 - b2) % 12
        if i1 == i2 and i1 in (0, 7) and (m2 - m1) * (b2 - b1) > 0:
            return True
    return False


def regla_rota(notas, armonias, rango):
    """La primera regla dura que rompe la melodía, o None si las cumple todas."""
    bajo, alto = rango
    armonia_en = _por_paso(armonias)
    for i, (paso, largo, n) in enumerate(notas):
        armonia = armonia_en(paso)
        pc = n % 12
        if not bajo <= n <= alto:
            return 'fuera del registro'
        if pc not in armonia.escala:
            return 'nota fuera de la escala'
        if es_fuerte(paso, largo) and pc not in armonia.notas:
            return 'tiempo fuerte sin nota del acorde'
        antes = notas[i - 1][2] if i else None
        despues = notas[i + 1][2] if i + 1 < len(notas) else None
        if pc not in armonia.notas and not ((antes is not None and abs(n - antes) <= 2)
                                            or (despues is not None and abs(despues - n) <= 2)):
            return 'adorno que no llega ni sale por grado'
        if antes is not None:
            d = n - antes
            if abs(d) > 12:
                return 'salto de más de una octava'
            if abs(d) == 6:
                return 'tritono'
            if abs(d) == 3 and abs(pasos_entre(antes, n, armonia.escala)) == 1:
                return 'segunda aumentada'
            if i >= 2:
                d0 = antes - notas[i - 2][2]
                if abs(d0) >= 5 and not (d * d0 < 0 and abs(d) <= 3):
                    return 'salto sin rellenar'
    if _paralelas(notas, armonias):
        return 'quintas u octavas paralelas con el bajo'
    return None


# ---------------------------------------------------------------------------
# el crítico

def _banda(x, bajo, alto, ancho):
    """1 dentro de [bajo, alto]; afuera baja como una campana."""
    if bajo <= x <= alto:
        return 1.0
    d = bajo - x if x < bajo else x - alto
    return math.exp(-(d / ancho) ** 2)


# Lo que el oído espera del siguiente intervalo: los chicos son los más probables. La
# sorpresa de un intervalo es su información en bits (-log2 de su probabilidad); es la
# idea de IDyOM, con un modelo de expectativa muy simple en lugar de uno aprendido.
_ESPERA = {i: math.exp(-abs(i) / 2.2) for i in range(-12, 13)}
_TOTAL_ESPERA = sum(_ESPERA.values())


def sorpresa(intervalo):
    return -math.log2(_ESPERA.get(intervalo, _ESPERA[12]) / _TOTAL_ESPERA)


# Síncopa de Longuet-Higgins y Lee: hay síncopa cuando una nota en un lugar débil del compás
# sigue sonando (o deja silencio) en un lugar más fuerte; vale la diferencia de pesos.
PESO_METRICO = [0, -4, -3, -4, -2, -4, -3, -4, -1, -4, -3, -4, -2, -4, -3, -4]


def sincopa(notas, compases):
    ataques = sorted(paso for paso, _, _ in notas)
    total = 0
    for a, siguiente in zip(ataques, ataques[1:] + [compases * 16]):
        fuertes = [PESO_METRICO[p % 16] for p in range(a + 1, siguiente)]
        if fuertes and max(fuertes) > PESO_METRICO[a % 16]:
            total += max(fuertes) - PESO_METRICO[a % 16]
    return total / compases


def _movimiento_contrario(notas, armonias):
    """De un compás al siguiente, cuántas veces la melodía y el bajo no van para el mismo lado."""
    sonando = _sonando_al_empezar(notas, len(armonias))
    buenos = total = 0
    for c in range(1, len(armonias)):
        m1, m2 = sonando[c - 1], sonando[c]
        if m1 is None or m2 is None:
            continue
        dm, db = m2 - m1, armonias[c].bajo - armonias[c - 1].bajo
        if dm == 0 and db == 0:
            continue
        total += 1
        if dm * db <= 0:
            buenos += 1
    return buenos / total if total else 1.0


PESOS_MELODIA = {'pasos': 1, 'clímax': 1, 'ámbito': .7, 'contorno': .7, 'repetidas': .5, 'síncopa': .7,
                 'contra el bajo': .6, 'sorpresa': .8}


def critico_melodia(notas, armonias, forma):
    """Puntos de 0 a 1 para una melodía, por regla, y el total."""
    alturas = [n for _, _, n in notas]
    intervalos = [b - a for a, b in zip(alturas, alturas[1:])]
    if len(intervalos) < 2:
        return {'total': 0.0}
    puntos = {}
    puntos['pasos'] = _banda(sum(1 for d in intervalos if abs(d) <= 2) / len(intervalos), .5, .8, .2)
    tope = max(alturas)
    compas_tope = next(p for p, _, n in notas if n == tope) // 16
    sitio = 1.0 if 4 <= compas_tope <= 6 else (.5 if 2 <= compas_tope <= 3 else .15)
    puntos['clímax'] = sitio * (1.0 if alturas.count(tope) == 1 else .4)
    puntos['ámbito'] = _banda(tope - min(alturas), 8, 15, 4)
    giros = sum(1 for a, b in zip(intervalos, intervalos[1:]) if a * b < 0)
    puntos['contorno'] = _banda(giros / (len(intervalos) - 1), .25, .6, .2)
    puntos['repetidas'] = _banda(sum(1 for d in intervalos if d == 0) / len(intervalos), 0, .25, .15)
    bajo_s, alto_s = (1.0, 4.5) if forma == 'oración' else (0.0, 3.0)
    puntos['síncopa'] = _banda(sincopa(notas, len(armonias)), bajo_s, alto_s, 1.5)
    puntos['contra el bajo'] = _banda(_movimiento_contrario(notas, armonias), .5, 1, .3)
    bits = [sorpresa(d) for d in intervalos]
    media = statistics.mean(bits)
    cierre = statistics.mean(bits[-3:])
    puntos['sorpresa'] = _banda(media, 2.6, 3.6, .6) * (1.0 if cierre <= media + .2 else .6)
    puntos['total'] = sum(PESOS_MELODIA[k] * puntos[k] for k in PESOS_MELODIA) / sum(PESOS_MELODIA.values())
    return puntos


def mejor_melodia(azar, forma, armonias, rango, tonica, intentos, solo_la_primera, rechazos):
    """Genera melodías y se queda con la de más puntos entre las que cumplen las reglas duras.
    Si ninguna las cumple, devuelve la de más puntos y dice qué regla rompe."""
    generar = _melodia_oracion if forma == 'oración' else _melodia_periodo
    mejor = respaldo = None
    for _ in range(intentos):
        notas, plan = generar(azar, armonias, rango, tonica)
        puntos = critico_melodia(notas, armonias, forma)
        rota = regla_rota(notas, armonias, rango)
        candidata = {'notas': notas, 'plan': plan, 'puntos': puntos, 'regla_rota': rota}
        if rota:
            rechazos[rota] += 1
            if respaldo is None or puntos['total'] > respaldo['puntos']['total']:
                respaldo = candidata
            continue
        if mejor is None or puntos['total'] > mejor['puntos']['total']:
            mejor = candidata
            if solo_la_primera:
                break
    return mejor or respaldo


OBJETIVO_TENSION = [.2, .3, .4, .5, .7, .85, .6, .25]  # sube hasta el compás 6 y se resuelve


def _distancia_quintas(a, b):
    d = (7 * (a - b)) % 12
    return min(d, 12 - d) / 6


def tension_por_compas(armonias, notas, tonica):
    """Tensión de cada compás, como en el modelo de Farbood pero simplificado: qué tan lejos está
    el acorde de la tónica, qué tan aguda va la melodía y cuántas notas tiene."""
    por_compas = [[] for _ in armonias]
    for paso, _, n in notas:
        por_compas[min(paso // 16, len(armonias) - 1)].append(n)
    todas = [n for _, _, n in notas] or [60]
    bajo, alto = min(todas), max(todas)
    densidad_max = max(1, max(len(a) for a in por_compas))
    menor = {(tonica + i) % 12 for i in MENOR_NATURAL}
    res = []
    for armonia, alturas in zip(armonias, por_compas):
        armonica = (_distancia_quintas(armonia.raiz, tonica) + (.2 if len(armonia.notas) == 4 else 0)
                    + (.2 if armonia.notas - menor else 0))
        altura = (statistics.mean(alturas) - bajo) / (alto - bajo) if alturas and alto > bajo else 0
        res.append(.45 * min(armonica, 1) + .35 * altura + .2 * len(alturas) / densidad_max)
    return res


def _correlacion(a, b):
    ma, mb = statistics.mean(a), statistics.mean(b)
    sa = math.sqrt(sum((x - ma) ** 2 for x in a))
    sb = math.sqrt(sum((y - mb) ** 2 for y in b))
    if sa == 0 or sb == 0:
        return 0.0
    return sum((x - ma) * (y - mb) for x, y in zip(a, b)) / (sa * sb)


def _huellas_de_compases(armonias, notas):
    por_compas = [[] for _ in armonias]
    for nota in notas:
        por_compas[min(nota[0] // 16, len(armonias) - 1)].append(nota)
    huellas = []
    for armonia, compas in zip(armonias, por_compas):
        primera = compas[0][2] if compas else 0
        huellas.append((armonia.grado, frozenset((p % 16, n - primera) for p, _, n in compas)))
    return huellas


def repeticion(secciones):
    """Qué parte de los pares de compases del loop se parecen mucho (mismo acorde y casi el mismo
    ritmo y contorno de melodía)."""
    huellas = []
    for armonias, notas in secciones:
        huellas += _huellas_de_compases(armonias, notas)
    pares = parecidos = 0
    for i in range(len(huellas)):
        for j in range(i + 1, len(huellas)):
            (ga, ma), (gb, mb) = huellas[i], huellas[j]
            melodia = len(ma & mb) / len(ma | mb) if (ma or mb) else 1.0
            pares += 1
            if .4 * (ga == gb) + .6 * melodia >= .75:
                parecidos += 1
    return parecidos / pares if pares else 0.0


PESOS_CRITICO = {'melodía': .35, 'tensión': .2, 'repetición': .15, 'voces': .1, 'cine': .1,
                 'sorpresa armónica': .1}


def critico_cancion(c, pesos, tonica):
    """Puntos de 0 a 1 para una canción candidata, por regla, y el total."""
    puntos = {}

    # voces: que los acordes se muevan poco, pero algo
    progresion = c['parte_a'] + c['parte_b']
    voces = conducir_voces([Armonia(tonica, g).notas for g in progresion])
    movimientos = [_distancia_voces(a, b) for a, b in zip(voces, voces[1:]) if a != b]
    puntos['voces'] = _banda(statistics.mean(movimientos), 1, 5, 2.5) if movimientos else .5

    # cine y sorpresa armónica, con los cambios de acorde de dentro de cada frase
    cambios = [(a, b) for parte in (c['parte_a'], c['parte_b']) for a, b in zip(parte, parte[1:]) if a != b]
    relaciones = [relacion_neorriemanniana(a, b) for a, b in cambios]
    if cambios:
        una = sum(1 for r in relaciones if r and len(r) == 1)
        dos = sum(1 for r in relaciones if r and len(r) == 2)
        puntos['cine'] = (una + .5 * dos) / len(cambios)
        bits = []
        for a, b in cambios:
            siguientes = pesos.get(a, {})
            total = sum(siguientes.values())
            p = siguientes.get(b, 0) / total if total else 0
            bits.append(-math.log2(p) if p > 0 else 6.0)
        puntos['sorpresa armónica'] = _banda(statistics.mean(bits), 1.0, 2.8, .8)
    else:
        puntos['cine'] = 0.0
        puntos['sorpresa armónica'] = .5

    mel_a, mel_b = c['melodia_a'], c['melodia_b']
    puntos['melodía'] = (2 * mel_a['puntos']['total'] + mel_b['puntos']['total']) / 3
    if mel_a['regla_rota'] or mel_b['regla_rota']:
        puntos['melodía'] *= .5

    ta = tension_por_compas(c['armonias_a'], mel_a['notas'], tonica)
    tb = tension_por_compas(c['armonias_b'], mel_b['notas'], tonica)
    puntos['tensión'] = (_correlacion(ta, OBJETIVO_TENSION) + _correlacion(tb, OBJETIVO_TENSION) + 2) / 4

    loop = [(c['armonias_a'], mel_a['notas'])] * 2 + [(c['armonias_b'], mel_b['notas']),
                                                      (c['armonias_a'], mel_a['notas'])]
    puntos['repetición'] = _banda(repeticion(loop), .05, .2, .06)

    puntos['total'] = sum(PESOS_CRITICO[k] * puntos[k] for k in PESOS_CRITICO) / sum(PESOS_CRITICO.values())
    return puntos


# ---------------------------------------------------------------------------
# la canción

INTENTOS_MELODIA = 60


def componer(perfil, semilla=1, tonalidad='auto', tempo='auto', solo_menor=True, aventura=1.0,
             cine=1.0, swing='auto', candidatas=24, sin=()):
    """Compone una canción. Devuelve {'texto': canción para el sintetizador, 'resumen': datos}.
    'sin' es una lista de reglas para apagar (ver REGLAS)."""
    sin = {sin} if isinstance(sin, str) else set(sin)
    desconocidas = sin - set(REGLAS)
    if desconocidas:
        raise ValueError(f'no conozco las reglas {sorted(desconocidas)} (son: {", ".join(REGLAS)})')

    # todo lo que no depende de la candidata sale de este sorteo, siempre en el mismo orden,
    # así apagar una regla no cambia lo demás
    figuras_azar = np.random.default_rng([semilla, 7919])
    sorteo_tonica = int(figuras_azar.integers(12))
    tonica = sorteo_tonica if tonalidad == 'auto' else leer_tonalidad(tonalidad)
    bpm = _tempo(perfil) if tempo == 'auto' else float(tempo)
    bajos = list(BAJOS)
    orden_bajos = figuras_azar.permutation(len(bajos))
    con_ritmo = [a for a in ACORDES if a != 'sostenidos']
    acordes = con_ritmo[int(figuras_azar.integers(len(con_ritmo)))]
    arpegio = list(ARPEGIOS)[int(figuras_azar.integers(len(ARPEGIOS)))]
    mascara = list(MASCARAS_ARPEGIO)[int(figuras_azar.integers(len(MASCARAS_ARPEGIO)))]
    hihat = list(HIHATS)[int(figuras_azar.integers(len(HIHATS)))]
    golpes = int(figuras_azar.integers(3, 6))
    percusion = [s for s in euclides(golpes, 16, int(figuras_azar.integers(16))) if s not in (4, 5, 6, 12, 13, 14)]
    sorteo_swing = float(figuras_azar.choice([.06, .08, .1, .12, .14]))
    swing_final = 0.0 if 'swing' in sin else (sorteo_swing if swing == 'auto' else float(swing))

    pesos = cadena(perfil, solo_menor, 2, aventura, 0.0 if 'cine' in sin else cine)
    if not pesos:
        raise RuntimeError('el perfil no trae suficientes cambios de acorde')
    durs = duraciones(perfil)
    inicio = _tonica(perfil, pesos)
    rango = registro_melodia(tonica)

    solo_la_primera = 'critico' in sin
    n_candidatas = 1 if solo_la_primera else max(1, int(candidatas))
    rechazos = Counter()
    mejor = None
    for j in range(n_candidatas):
        azar = np.random.default_rng([semilla, j])
        try:
            parte_a = frase(azar, pesos, inicio, inicio, durs)
            desde_b = _elegir(azar, pesos[inicio]) if inicio in pesos else inicio
            parte_b = frase(azar, pesos, desde_b, inicio, durs)
        except RuntimeError:
            continue
        c = {'parte_a': parte_a, 'parte_b': parte_b,
             'armonias_a': [Armonia(tonica, g) for g in parte_a],
             'armonias_b': [Armonia(tonica, g) for g in parte_b]}
        c['melodia_a'] = mejor_melodia(azar, 'oración', c['armonias_a'], rango, tonica, INTENTOS_MELODIA,
                                       solo_la_primera, rechazos)
        c['melodia_b'] = mejor_melodia(azar, 'período', c['armonias_b'], rango, tonica, INTENTOS_MELODIA,
                                       solo_la_primera, rechazos)
        c['puntos'] = critico_cancion(c, pesos, tonica)
        if mejor is None or c['puntos']['total'] > mejor['puntos']['total']:
            mejor = c
    if mejor is None:
        raise RuntimeError('no pude armar ninguna progresión con este perfil')

    adornada = adornar(mejor['melodia_a']['notas'], mejor['armonias_a'], 4, np.random.default_rng([semilla, 4242]))

    resumen = {
        'version': 2,
        'semilla': semilla,
        'tonalidad': NOTAS[tonica] + ' menor',
        'tonica': tonica,
        'tempo': bpm,
        'swing': swing_final,
        'aventura': aventura,
        'cine': cine,
        'sin': sorted(sin),
        'parte_a': mejor['parte_a'],
        'parte_b': mejor['parte_b'],
        'parte_a_acordes': [nombre_acorde(g, tonica) for g in mejor['parte_a']],
        'parte_b_acordes': [nombre_acorde(g, tonica) for g in mejor['parte_b']],
        'melodia_a': mejor['melodia_a'],
        'melodia_a_adornada': adornada,
        'melodia_b': mejor['melodia_b'],
        'bajo': {'A': bajos[orden_bajos[0]], 'A3': bajos[orden_bajos[1]]},
        'acordes': acordes,
        'arpegio': arpegio,
        'mascara': mascara,
        'hihat': hihat,
        'percusion': percusion,
        'puntos': mejor['puntos'],
        'candidatas': n_candidatas,
        'rechazos': rechazos,
        'compases': COMPASES,
    }
    return {'texto': _escribir(resumen), 'resumen': resumen}


def _escribir(r):
    """La canción en el formato del sintetizador: intro de 8 compases que se abre poco a poco y
    luego A A' B A'', que se repite."""
    sin = set(r['sin'])
    con_energia = 'energia' not in sin
    tonica = r['tonica']

    # primero el plan de cada compás: sección, acorde, posición del acorde y qué capas suenan
    plan = []
    for seccion, compases, progresion, e0, e1 in FORMA:
        tipo = tipo_de_seccion(seccion)
        grados = r['parte_a'] if progresion == 'A' else r['parte_b']
        for i in range(compases):
            if con_energia:
                capas = capas_con_energia(tipo, energia_del_compas(e0, e1, i, compases))
            else:
                capas = {nombre for nombre, _ in CAPAS[tipo]}
            plan.append({'seccion': seccion, 'tipo': tipo, 'i': i, 'n': compases,
                         'armonia': Armonia(tonica, grados[i % len(grados)]), 'capas': capas})
    if 'voces' in sin:
        voces = [sorted(55 + (b['armonia'].raiz + i - 55) % 12 for i in CALIDADES[b['armonia'].calidad])
                 for b in plan]
    else:
        voces = conducir_voces([b['armonia'].notas for b in plan])

    lineas = [
        f"# compuesta con la semilla {r['semilla']} (compositor v2): {r['tonalidad']}, {r['tempo']} BPM,"
        f" swing {r['swing']:.2f}",
        f"# A: {' '.join(r['parte_a_acordes'])}",
        f"# B: {' '.join(r['parte_b_acordes'])}",
        f"# crítico: {r['puntos']['total']:.2f}, la mejor de {r['candidatas']}",
        f"tempo {r['tempo']:.2f}",
        f"swing {r['swing']:.3f}",
        f'pasos {COMPASES * 16}',
        f'loop {COMPASES_INTRO * 16}',
        '# paso pista duracion fuerza notas...',
    ]

    def nota(paso, pista, largo, fuerza, notas=()):
        extra = ''.join(f' {n}' for n in notas)
        lineas.append(f'{paso} {pista} {largo} {fuerza:.2f}{extra}')

    # automatizaciones y melodía, sección por sección
    melodias = {'A': r['melodia_a']['notas'], 'A2': r['melodia_a_adornada'], 'A3': r['melodia_a_adornada'],
                'B': r['melodia_b']['notas']}
    compas = 0
    for seccion, compases, _, _, _ in FORMA:
        base = compas * 16
        if con_energia:
            if seccion == 'intro':
                nota(base, 'filtro', 0, .12)
                nota(base, 'filtro', compases * 16, 1)
                nota(base + (compases - 1) * 16, 'subida', 16, .6)
            elif seccion == 'B':
                nota(base, 'filtro', 16, .35)
                nota(base + 4 * 16, 'filtro', 4 * 16, 1)
                nota(base + (compases - 2) * 16, 'subida', 32, .9)
            else:
                nota(base, 'platillo', 1, {'A': .8, 'A2': .55, 'A3': 1.0}[seccion])
        if 'melodia' not in sin and seccion in melodias:
            for paso, largo, altura in melodias[seccion]:
                compas_nota = plan[compas + min(paso // 16, compases - 1)]
                if 'melodia' not in compas_nota['capas']:
                    continue
                fuerza = (.85 if es_fuerte(paso, largo) else .65) * (.85 if seccion == 'B' else 1)
                alturas = [altura, altura - 12] if 'melodia_doble' in compas_nota['capas'] else [altura]
                nota(base + paso, 'melodia', largo, fuerza, alturas)
        compas += compases

    # batería, bajo, acordes y arpegio, compás por compás
    for c, b in enumerate(plan):
        base = c * 16
        capas, armonia, voz = b['capas'], b['armonia'], voces[c]
        ultimo = b['i'] == b['n'] - 1
        construccion = con_energia and b['tipo'] == 'B' and b['i'] >= b['n'] - 2
        relleno = ultimo and not construccion

        # bombo en cada tiempo; al final de cada sección deja lugar al redoble
        if 'bombo' in capas:
            for tiempo in range(4):
                if not (relleno and tiempo == 3):
                    nota(base + tiempo * 4, 'bombo', 1, 1)

        # clap en 2 y 4 con redoble al final; al final de la B, la subida: negras, corcheas y
        # semicorcheas cada vez más fuertes, y un silencio justo antes de que vuelva todo
        if construccion:
            if not ultimo:
                for j, s in enumerate((0, 4, 8, 12)):
                    nota(base + s, 'clap', 1, .4 + .05 * j)
            else:
                for j, s in enumerate((0, 2, 4, 6)):
                    nota(base + s, 'clap', 1, .55 + .04 * j)
                for j, s in enumerate(range(8, 14)):
                    nota(base + s, 'clap', 1, .7 + .05 * j)
        elif 'clap' in capas:
            nota(base + 4, 'clap', 1, .9)
            if relleno:
                for j, fuerza in enumerate((.45, .6, .75, .95)):
                    nota(base + 12 + j, 'clap', 1, fuerza)
            else:
                nota(base + 12, 'clap', 1, .9)

        # percusión: claps suaves con un ritmo euclidiano
        if 'percusion' in capas and not construccion:
            for s in r['percusion']:
                if not (relleno and s >= 12):
                    nota(base + s, 'clap', 1, .28)

        # hi-hats abiertos entre tiempos; cerrados con el patrón de la semilla
        if 'hihat_abierto' in capas:
            for s in (2, 6, 10, 14):
                if not (construccion and ultimo and s == 14):
                    nota(base + s, 'hihat_abierto', 1, .7)
        if 'hihat' in capas:
            for s in HIHATS[r['hihat']]:
                nota(base + s, 'hihat', 1, .34 if s % 2 == 0 else .26)

        # bajo; si el acorde cambia en el compás que sigue, la última nota se acerca medio tono
        if 'bajo' in capas:
            figura = BAJOS[r['bajo']['A3' if b['seccion'] == 'A3' else 'A']]
            siguiente = plan[c + 1] if c + 1 < len(plan) else plan[COMPASES_INTRO]
            cambia = siguiente['armonia'].raiz != armonia.raiz and 'bajo' in siguiente['capas']
            for j, (s, salto, largo, fuerza) in enumerate(figura):
                altura = armonia.bajo + salto
                if cambia and j == len(figura) - 1 and s >= 12:
                    destino = siguiente['armonia'].bajo
                    altura = destino - 1 if destino > altura else destino + 1
                nota(base + s, 'bajo', largo, fuerza, [altura])

        # acordes: sostenidos en la intro y en la B, con ritmo en las A
        if 'acordes' in capas:
            if b['tipo'] == 'A':
                figura, suave = ACORDES[r['acordes']], 1
            else:
                figura, suave = ACORDES['sostenidos'], (.8 if b['tipo'] == 'intro' else .7)
            for s, largo, fuerza in figura:
                nota(base + s, 'acorde', largo, fuerza * suave, voz)

        # arpegio (se oye según la intensidad de la partida)
        if 'arpegio' in capas:
            orden = ARPEGIOS[r['arpegio']]
            for s in MASCARAS_ARPEGIO[r['mascara']]:
                altura = voz[orden[s % len(orden)] % len(voz)] + 12
                nota(base + s, 'arpegio', 1, .8 if s % 4 == 0 else .55, [altura])

    return '\n'.join(lineas) + '\n'


# ---------------------------------------------------------------------------
# para mostrar

def _melodia_texto(notas, compases=COMPASES_FRASE):
    por_compas = [[] for _ in range(compases)]
    for paso, _, n in notas:
        por_compas[min(paso // 16, compases - 1)].append(nombre_nota(n))
    return ' | '.join(' '.join(c) if c else '-' for c in por_compas)


def _cambios_de_cine(progresion, tonica):
    vistos = []
    for a, b in zip(progresion, progresion[1:]):
        relacion = relacion_neorriemanniana(a, b) if a != b else ''
        if relacion:
            texto = f'{nombre_acorde(a, tonica)}→{nombre_acorde(b, tonica)} {relacion}'
            if texto not in vistos:
                vistos.append(texto)
    return f"   cambios P/L/R: {', '.join(vistos)}" if vistos else ''


def describir(r):
    """Texto corto para mostrar una canción compuesta."""
    if r.get('version') != 2:
        raise ValueError('este resumen no es del compositor v2')
    t = r['tonica']
    p = r['puntos']
    plan_a, plan_b = r['melodia_a']['plan'], r['melodia_b']['plan']
    lineas = [
        f"{r['tonalidad']}, {r['tempo']} BPM, swing {r['swing']:.2f}, {r['compases']} compases"
        f" (intro de {COMPASES_INTRO} y luego A A' B A'' en loop)",
        f"  A: {' '.join(r['parte_a_acordes'])}   ({' '.join(r['parte_a'])}){_cambios_de_cine(r['parte_a'], t)}",
        f"  B: {' '.join(r['parte_b_acordes'])}   ({' '.join(r['parte_b'])}){_cambios_de_cine(r['parte_b'], t)}",
        f"  melodía A (oración: idea de {plan_a.get('idea')}, repetición {plan_a.get('repetición')},"
        f" fragmentos {plan_a.get('fragmentos')}, cierra en {plan_a.get('cierra en')}):",
        f"     {_melodia_texto(r['melodia_a']['notas'])}",
        f"  melodía B (período: pregunta en {plan_b.get('pregunta en')}, cierra en {plan_b.get('cierra en')}):",
        f"     {_melodia_texto(r['melodia_b']['notas'])}",
        f"  bajo '{r['bajo']['A']}' (en A'' '{r['bajo']['A3']}'), acordes '{r['acordes']}',"
        f" arpegio '{r['arpegio']}' en {r['mascara']}, hi-hats '{r['hihat']}'",
        f"  crítico: {p['total']:.2f}, la mejor de {r['candidatas']} ("
        + ', '.join(f'{k} {p[k]:.2f}' for k in PESOS_CRITICO) + ')',
    ]
    for nombre, mel in (('A', r['melodia_a']), ('B', r['melodia_b'])):
        if mel['regla_rota']:
            lineas.append(f"  ojo: ninguna melodía {nombre} cumplió todas las reglas duras; esta rompe"
                          f" '{mel['regla_rota']}'")
    rechazos = r['rechazos']
    if rechazos:
        comunes = ', '.join(f'{regla} {veces}' for regla, veces in rechazos.most_common(3))
        lineas.append(f"  reglas duras: se tiraron {sum(rechazos.values())} melodías (más seguido: {comunes})")
    if r['sin']:
        lineas.append(f"  reglas apagadas: {', '.join(r['sin'])}")
    return '\n'.join(lineas)
