"""Huella de estilo para la música de Armagetron 3D.

Mide en una canción (MP3, WAV, FLAC...) cosas generales, sin transcribir
melodías: el tempo, la tonalidad, el acorde de cada compás, en qué
dieciseisavos del compás caen el bombo, el clap, el hi-hat, el bajo y los
acordes, y cómo se mueve el brillo (qué tanto se abre el "filtro").

Con eso arma una ficha por canción, un perfil que junta varias, y un loop
"espejo" para escucharlo con el sintetizador del juego.

Versión 2: acordes limpios (sin los cambios falsos entre un acorde y el mismo
con séptima), aviso de qué canciones tienen un pulso claro de batería (solo
esas aportan ritmo al perfil), canciones que solo aportan ritmo, duplicados
ignorados, y un loop espejo de 16 compases con los acordes reales y una
batería que se sortea compás por compás.

Se usa desde el notebook batch/fork3d/huella_estilo_colab.ipynb.
"""

import os
import re
import statistics

import numpy as np
import librosa

SR = 22050            # frecuencia de muestreo para analizar
HOP = 256             # muestras entre cuadros de análisis (unos 12 ms)
UMBRAL_GOLPE = 0.35   # qué tan fuerte tiene que ser un ataque (0 a 1) para contarlo como golpe

NOTAS = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B']

# calidades de acorde que se buscan, como distancias en semitonos desde la raíz
CALIDADES = {
    '': (0, 4, 7),
    'm': (0, 3, 7),
    '7': (0, 4, 7, 10),
    'maj7': (0, 4, 7, 11),
    'm7': (0, 3, 7, 10),
}

# grados de la escala, para comparar canciones en tonalidades distintas
GRADOS = ['I', 'bII', 'II', 'bIII', 'III', 'IV', '#IV', 'V', 'bVI', 'VI', 'bVII', 'VII']

# perfiles de Krumhansl-Kessler: qué tanto suena cada nota en una tonalidad mayor o menor
PERFIL_MAYOR = np.array([6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88])
PERFIL_MENOR = np.array([6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17])

# instrumento: (pista de donde se mide, banda de frecuencias en Hz)
BANDAS = {
    'bombo': ('bateria', 30, 120),
    'clap': ('bateria', 1000, 3500),
    'hihat': ('bateria', 6000, 10500),
    'bajo': ('bajo', 30, 300),
    'acordes': ('armonia', 300, 4000),
}
INSTRUMENTOS = list(BANDAS)
BATERIA = ('bombo', 'clap', 'hihat')

EXTENSIONES = ('.mp3', '.wav', '.flac', '.ogg', '.m4a', '.aac')


def nombre_base(ruta):
    """Nombre de la canción sin carpeta, extensión ni el " (1)" que agregan las copias."""
    nombre = os.path.splitext(os.path.basename(ruta))[0]
    return re.sub(r'\s*\(\d+\)$', '', nombre).strip()


# ---------------------------------------------------------------------------
# separar instrumentos

_MODELO_DEMUCS = None


def _separar_demucs(ruta):
    """Separa con Demucs (htdemucs) directo en memoria, sin las funciones de
    torchaudio para cargar y guardar archivos (desde torchaudio 2.9 necesitan
    TorchCodec)."""
    global _MODELO_DEMUCS
    import torch
    from demucs.apply import apply_model
    from demucs.pretrained import get_model

    if _MODELO_DEMUCS is None:
        _MODELO_DEMUCS = get_model('htdemucs')
        _MODELO_DEMUCS.eval()
    modelo = _MODELO_DEMUCS
    dispositivo = 'cuda' if torch.cuda.is_available() else 'cpu'

    audio, _ = librosa.load(ruta, sr=modelo.samplerate, mono=False)
    if audio.ndim == 1:
        audio = np.stack([audio, audio])
    audio = audio[:2]
    if audio.shape[0] == 1:
        audio = np.concatenate([audio, audio])

    mezcla = torch.tensor(audio, dtype=torch.float32)
    referencia = mezcla.mean(0)
    media = float(referencia.mean())
    desviacion = float(referencia.std()) + 1e-8
    entrada = ((mezcla - media) / desviacion)[None].to(dispositivo)
    with torch.no_grad():
        fuentes = apply_model(modelo, entrada, device=dispositivo, progress=False)[0]
    fuentes = fuentes * desviacion + media

    pistas = {}
    for nombre, fuente in zip(modelo.sources, fuentes):
        mono = fuente.mean(0).cpu().numpy()
        pistas[nombre] = librosa.resample(mono, orig_sr=modelo.samplerate, target_sr=SR)
    return pistas


def separar(ruta, usar_demucs=True):
    """Pistas mono: mezcla, bateria, bajo y armonia (sintetizadores y teclados).

    Con Demucs cada una es un instrumento separado. Sin Demucs (o si falla), se
    separa solo lo percusivo de lo armónico, y el bajo y los acordes se distinguen
    después por banda de frecuencia."""
    mezcla, _ = librosa.load(ruta, sr=SR, mono=True)
    if usar_demucs:
        try:
            pistas = _separar_demucs(ruta)
            n = min([len(mezcla)] + [len(p) for p in pistas.values()])
            return {
                'mezcla': mezcla[:n],
                'bateria': pistas['drums'][:n],
                'bajo': pistas['bass'][:n],
                'armonia': pistas['other'][:n],
                'metodo': 'demucs',
            }
        except Exception as error:  # cualquier problema con Demucs: seguimos sin él
            print(f'  Demucs no funcionó ({type(error).__name__}: {error}); sigo con la separación simple.')
    armonia, percusion = librosa.effects.hpss(mezcla)
    return {'mezcla': mezcla, 'bateria': percusion, 'bajo': armonia, 'armonia': armonia, 'metodo': 'simple'}


# ---------------------------------------------------------------------------
# tiempo

def rejilla(bateria, duracion):
    """Tempo y tiempos de cada beat como una rejilla fija (la música electrónica no
    cambia de tempo). Devuelve (bpm, segundos por beat, tiempos de los beats)."""
    envolvente = librosa.onset.onset_strength(y=bateria, sr=SR, hop_length=HOP)
    _, golpes = librosa.beat.beat_track(onset_envelope=envolvente, sr=SR, hop_length=HOP,
                                        start_bpm=120, tightness=400)
    tiempos = librosa.frames_to_time(golpes, sr=SR, hop_length=HOP)
    if len(tiempos) < 16:
        raise RuntimeError('no encontré un pulso claro')

    # recta que mejor pasa por los beats: así un error de medio por ciento no se acumula en 5 minutos
    periodo = float(np.median(np.diff(tiempos)))
    inicio = float(tiempos[0])
    for _ in range(3):
        k = np.round((tiempos - inicio) / periodo)
        pendiente, ordenada = np.polyfit(k, tiempos, 1)
        periodo, inicio = float(pendiente), float(ordenada)
        cerca = np.abs(tiempos - (inicio + k * periodo)) < .25 * periodo
        if cerca.sum() >= 16:
            tiempos = tiempos[cerca]

    if not .2 < periodo < 2:
        raise RuntimeError(f'pulso fuera de rango ({60 / periodo if periodo else 0:.0f} BPM)')

    # la mitad o el doble del tempo real es el error típico; se deja entre 90 y 160
    while 60 / periodo < 90:
        periodo /= 2
    while 60 / periodo > 160:
        periodo *= 2

    inicio -= np.floor(inicio / periodo) * periodo
    cuantos = int((duracion - inicio) / periodo)
    return 60 / periodo, periodo, inicio + np.arange(cuantos) * periodo


def _por_tramos(matriz, limites):
    """Promedio de cada fila de la matriz (filas x cuadros) entre tiempos consecutivos."""
    cuadros = librosa.time_to_frames(limites, sr=SR, hop_length=HOP)
    cuadros = np.clip(cuadros, 0, matriz.shape[1] - 1)
    columnas = [matriz[:, a:max(b, a + 1)].mean(axis=1) for a, b in zip(cuadros[:-1], cuadros[1:])]
    return np.array(columnas).T


def _unitario(matriz):
    return matriz / (np.linalg.norm(matriz, axis=0, keepdims=True) + 1e-9)


def _fase_compas(croma_beats):
    """En cuál de los 4 beats empieza el compás: donde más cambia la armonía."""
    puntajes = []
    for fase in range(4):
        idx = np.arange(fase, croma_beats.shape[1], 4)
        idx = idx[idx >= 1]
        if len(idx) == 0:
            puntajes.append(0)
            continue
        cambio = 1 - (croma_beats[:, idx - 1] * croma_beats[:, idx]).sum(axis=0)
        puntajes.append(float(cambio.mean()))
    return int(np.argmax(puntajes))


# ---------------------------------------------------------------------------
# golpes por dieciseisavo

def _ataques(espectro, bajo_hz, alto_hz):
    """Qué tanto sube de golpe la energía de una banda, cuadro por cuadro."""
    frecuencias = librosa.fft_frequencies(sr=SR, n_fft=2048)
    energia = espectro[(frecuencias >= bajo_hz) & (frecuencias < alto_hz)].sum(axis=0)
    nivel = np.log1p(energia / (np.median(energia) + 1e-12))
    return np.maximum(np.diff(nivel, prepend=nivel[0]), 0)


def _fuerza_en(ataques, tiempos, ventana=.03):
    """El ataque más fuerte cerca de cada tiempo (más o menos 30 ms)."""
    cuadros = librosa.time_to_frames(tiempos, sr=SR, hop_length=HOP)
    ancho = max(1, int(round(ventana * SR / HOP)))
    salida = np.zeros(len(cuadros))
    for i, c in enumerate(cuadros):
        a, b = max(0, c - ancho), min(len(ataques), c + ancho + 1)
        if b > a:
            salida[i] = ataques[a:b].max()
    return salida


# ---------------------------------------------------------------------------
# armonía

_PLANTILLAS = []
for _raiz in range(12):
    for _calidad, _intervalos in CALIDADES.items():
        _v = np.zeros(12)
        _v[[(_raiz + i) % 12 for i in _intervalos]] = 1
        _PLANTILLAS.append((_raiz, _calidad, _v / np.linalg.norm(_v)))


def _acorde(croma, croma_bajo):
    """El acorde que mejor encaja con el croma de un compás; la nota del bajo ayuda a elegir la raíz."""
    mejor = (-1e9, 0, '')
    for raiz, calidad, plantilla in _PLANTILLAS:
        puntos = float(croma @ plantilla) + .2 * float(croma_bajo[raiz])
        if len(CALIDADES[calidad]) == 4:
            puntos -= .02  # con la duda, mejor el acorde simple
        if puntos > mejor[0]:
            mejor = (puntos, raiz, calidad)
    return mejor[1], mejor[2]


def _tonalidad(croma_total):
    mejor = (-2.0, 0, 'menor')
    for tonica in range(12):
        for modo, perfil in (('mayor', PERFIL_MAYOR), ('menor', PERFIL_MENOR)):
            r = float(np.corrcoef(np.roll(perfil, tonica), croma_total)[0, 1])
            if r > mejor[0]:
                mejor = (r, tonica, modo)
    return mejor[1], mejor[2]


def nombre_acorde(raiz, calidad):
    return NOTAS[raiz] + calidad


def grado(raiz, calidad, tonica):
    """El acorde como grado de la tonalidad (i, iv, bVI, V7...), para juntar canciones en tonos distintos."""
    numeral = GRADOS[(raiz - tonica) % 12]
    if calidad in ('m', 'm7'):
        numeral = numeral.lower()
    return numeral + {'': '', 'm': '', '7': '7', 'maj7': 'maj7', 'm7': '7'}[calidad]


def _limpiar(acordes, ventana=4):
    """Quita los cambios falsos de calidad sobre la misma raíz (Am <-> Am7, C <-> Cmaj7...):
    en cada compás se queda la calidad más común de esa raíz en los compases cercanos.
    Casi siempre es la melodía metiéndose en la medición. Los cambios de raíz no se tocan."""
    limpios = []
    for b, (raiz, _) in enumerate(acordes):
        cercanos = [c for r, c in acordes[max(0, b - ventana):b + ventana + 1] if r == raiz]
        limpios.append((raiz, max(sorted(set(cercanos)), key=cercanos.count)))
    return limpios


def _periodo(acordes):
    """Cada cuántos compases se repite la progresión (1, 2, 4 u 8) y qué tanto se cumple."""
    mejor = (0.0, 8)
    for p in (1, 2, 4, 8):
        if len(acordes) <= p:
            continue
        iguales = float(np.mean([acordes[b] == acordes[b - p] for b in range(p, len(acordes))]))
        if iguales >= .6:
            return p, iguales
        if iguales > mejor[0]:
            mejor = (iguales, p)
    return mejor[1], mejor[0]


def probabilidades(valores):
    """Del mapa de ritmo de un instrumento, la probabilidad de golpe en cada casilla por
    encima del ruido de fondo de la canción. Todo cero si no hay un patrón claro."""
    v = np.array(valores, dtype=float)
    base, tope = float(np.median(v)), float(v.max())
    if tope - base < .2:
        return np.zeros(len(v))
    return np.clip((v - base) / (tope - base), 0, 1)


def _pulso_claro(ritmo):
    """Hay batería constante si algún golpe cae en la misma casilla en más de la mitad
    de los compases y destaca del resto."""
    for instrumento in BATERIA:
        v = np.array(ritmo[instrumento])
        if v.max() >= .5 and v.max() - np.median(v) >= .3:
            return True
    return False


def _progresion_tipica(acordes, periodo):
    """El acorde más común en cada lugar de la progresión."""
    tipica = []
    for lugar in range(periodo):
        candidatos = acordes[lugar::periodo]
        tipica.append(max(sorted(set(candidatos)), key=candidatos.count))
    return tipica


# ---------------------------------------------------------------------------
# la ficha de una canción

def analizar(ruta, usar_demucs=True, uso='todo'):
    """Mide una canción y devuelve su ficha (un diccionario que se puede guardar como JSON).
    uso='solo ritmo' marca canciones cuya armonía no entra al perfil."""
    nombre = nombre_base(ruta)
    pistas = separar(ruta, usar_demucs)
    duracion = len(pistas['mezcla']) / SR

    tempo, periodo, beats = rejilla(pistas['bateria'], duracion)

    croma = _unitario(librosa.feature.chroma_cqt(y=pistas['armonia'], sr=SR, hop_length=HOP))
    croma_bajo = librosa.feature.chroma_cqt(y=pistas['bajo'], sr=SR, hop_length=HOP,
                                            fmin=librosa.note_to_hz('C1'), n_octaves=3)

    # compases: grupos de 4 beats que empiezan donde más cambia la armonía
    croma_beats = _unitario(_por_tramos(croma, np.append(beats, beats[-1] + periodo)))
    fase = _fase_compas(croma_beats)
    inicios = beats[fase::4]
    inicios = inicios[inicios + 4 * periodo <= duracion]
    n = len(inicios)
    if n < 4:
        raise RuntimeError('la canción es muy corta para medirla')
    limites = np.append(inicios, inicios[-1] + 4 * periodo)

    # acordes y tonalidad
    croma_compas = _unitario(_por_tramos(croma, limites))
    bajo_compas = _por_tramos(croma_bajo, limites)
    bajo_compas = bajo_compas / (bajo_compas.max(axis=0, keepdims=True) + 1e-9)
    crudos = [_acorde(croma_compas[:, i], bajo_compas[:, i]) for i in range(n)]
    acordes = _limpiar(crudos)
    tonica, modo = _tonalidad(croma_compas.sum(axis=1))
    periodo_prog, repeticion = _periodo(acordes)
    tipica = _progresion_tipica(acordes, periodo_prog)

    # golpes en cada dieciseisavo de cada compás
    casillas = (inicios[:, None] + np.arange(16)[None, :] * periodo / 4).ravel()
    espectros = {}
    ritmo = {}
    for instrumento, (pista, bajo_hz, alto_hz) in BANDAS.items():
        senal = pistas[pista]
        if id(senal) not in espectros:
            espectros[id(senal)] = np.abs(librosa.stft(senal, n_fft=2048, hop_length=HOP)) ** 2
        fuerza = _fuerza_en(_ataques(espectros[id(senal)], bajo_hz, alto_hz), casillas).reshape(n, 16)
        referencia = np.percentile(fuerza, 98)
        if referencia > 0:
            fuerza = np.clip(fuerza / referencia, 0, 1)
        ritmo[instrumento] = (fuerza >= UMBRAL_GOLPE).mean(axis=0)

    # brillo de cada compás: el centro de gravedad del espectro de la armonía
    centroide = librosa.feature.spectral_centroid(y=pistas['armonia'], sr=SR, hop_length=HOP)
    brillo_log = np.log(_por_tramos(centroide, limites)[0] + 1)
    p10, p90 = np.percentile(brillo_log, [10, 90])
    brillo = np.clip((brillo_log - p10) / (p90 - p10 + 1e-9), 0, 1)
    cambios = float(np.sum(np.abs(np.diff(brillo)) > .25)) / n * 8

    return {
        'cancion': nombre,
        'archivo': ruta,
        'separacion': pistas['metodo'],
        'tempo': round(float(tempo), 2),
        'compases': n,
        'inicio_primer_compas': round(float(inicios[0]), 3),
        'tonalidad': NOTAS[tonica] + (' menor' if modo == 'menor' else ' mayor'),
        'tonica': int(tonica),
        'modo': modo,
        'acordes': [nombre_acorde(r, c) for r, c in acordes],
        'acordes_notas': [[int(r), c] for r, c in acordes],
        'acordes_crudos': [nombre_acorde(r, c) for r, c in crudos],
        'grados': [grado(r, c, tonica) for r, c in acordes],
        'progresion_se_repite_cada': int(periodo_prog),
        'que_tanto_se_repite': round(float(repeticion), 2),
        'progresion_tipica': [nombre_acorde(r, c) for r, c in tipica],
        'progresion_tipica_notas': [[int(r), c] for r, c in tipica],
        'ritmo': {i: [round(float(v), 2) for v in ritmo[i]] for i in INSTRUMENTOS},
        'pulso_claro': _pulso_claro(ritmo),
        'uso': uso,
        'brillo': [round(float(v), 2) for v in brillo],
        'brillo_rango': round(float(np.exp(p90 - p10)), 2),
        'brillo_cambios_por_8_compases': round(cambios, 2),
    }


def resumen(ficha):
    """Texto corto con lo principal de una ficha."""
    lineas = [
        ficha['cancion'],
        f"  tempo {ficha['tempo']:.1f} BPM, {ficha['compases']} compases, {ficha['tonalidad']}"
        f" (separación: {ficha['separacion']})",
        '  batería: ' + ('pulso claro, su ritmo entra al perfil' if ficha['pulso_claro']
                         else 'sin pulso claro, su ritmo no entra al perfil')
        + (' | solo aporta ritmo' if ficha.get('uso') == 'solo ritmo' else ''),
        f"  progresión que más se repite, cada {ficha['progresion_se_repite_cada']} compases"
        f" ({ficha['que_tanto_se_repite']:.0%} de las veces): {' - '.join(ficha['progresion_tipica'])}",
        '  acorde de cada compás (ya limpio):',
    ]
    acordes = ficha['acordes']
    for i in range(0, len(acordes), 8):
        lineas.append(f'    {i + 1:>3}: ' + ' '.join(f'{a:<6}' for a in acordes[i:i + 8]))
    return '\n'.join(lineas)


# ---------------------------------------------------------------------------
# el perfil de varias canciones

def _duraciones(acordes):
    """Cuántos compases dura cada acorde antes de cambiar."""
    duraciones = []
    largo = 1
    for a, b in zip(acordes[:-1], acordes[1:]):
        if a == b:
            largo += 1
        else:
            duraciones.append(largo)
            largo = 1
    duraciones.append(largo)
    return duraciones


def perfil(fichas):
    """Junta las fichas. La armonía sale de todas las canciones (salvo las de 'solo ritmo'):
    acordes más usados como grados, qué acorde sigue a cuál, cuánto dura cada acorde y
    cada cuánto se repiten las progresiones. El ritmo sale solo de las canciones con
    pulso claro. Las copias de una misma canción cuentan una vez."""
    unicas = {}
    for f in fichas:
        unicas.setdefault(f['cancion'], f)
    fichas = list(unicas.values())
    con_armonia = [f for f in fichas if f.get('uso', 'todo') != 'solo ritmo']
    con_ritmo = [f for f in fichas if f.get('pulso_claro')]

    transiciones, cambios, frecuencias, periodos, modos, duraciones = {}, {}, {}, {}, {}, {}
    for f in con_armonia:
        grados = f['grados']
        for a, b in zip(grados[:-1], grados[1:]):
            clave = f'{a} -> {b}'
            transiciones[clave] = transiciones.get(clave, 0) + 1
            if a != b:
                cambios[clave] = cambios.get(clave, 0) + 1
        for g in grados:
            frecuencias[g] = frecuencias.get(g, 0) + 1
        for d in _duraciones(grados):
            clave = str(d) if d < 8 else '8+'
            duraciones[clave] = duraciones.get(clave, 0) + 1
        p = str(f['progresion_se_repite_cada'])
        periodos[p] = periodos.get(p, 0) + 1
        modos[f['modo']] = modos.get(f['modo'], 0) + 1

    def ordenado(d):
        return dict(sorted(d.items(), key=lambda kv: (-kv[1], kv[0])))

    tempos = [f['tempo'] for f in fichas]
    ritmo = None
    if con_ritmo:
        ritmo = {i: [round(float(np.mean([f['ritmo'][i][s] for f in con_ritmo])), 2) for s in range(16)]
                 for i in INSTRUMENTOS}
    return {
        'version': 2,
        'canciones': [f['cancion'] for f in fichas],
        'canciones_armonia': [f['cancion'] for f in con_armonia],
        'canciones_ritmo': [f['cancion'] for f in con_ritmo],
        'tempo': {'minimo': min(tempos), 'mediana': statistics.median(tempos), 'maximo': max(tempos)},
        'tempo_canciones_ritmo': [f['tempo'] for f in con_ritmo],
        'modos': ordenado(modos),
        'acordes_mas_usados': ordenado(frecuencias),
        'transiciones': ordenado(transiciones),
        'cambios': ordenado(cambios),
        'duracion_acordes_compases': ordenado(duraciones),
        'progresion_se_repite_cada': ordenado(periodos),
        'ritmo': ritmo,
        'brillo_rango': round(float(np.mean([f['brillo_rango'] for f in fichas])), 2),
        'brillo_cambios_por_8_compases': round(float(np.mean([f['brillo_cambios_por_8_compases'] for f in fichas])), 2),
    }


# ---------------------------------------------------------------------------
# escuchar

def inicio_fragmento(ficha, compases=16):
    """Desde qué compás se toma el fragmento para comparar: cerca de la mitad, en múltiplo de 8."""
    n = ficha['compases']
    return max(0, min(n - compases, (n // 2) // 8 * 8))


def cancion_espejo(ficha, compases=16, semilla=0):
    """Loop con lo medido, en el formato de canción del sintetizador:
    - los acordes reales (ya limpios) de los mismos compases que fragmento_original,
    - si la canción tiene pulso claro, una batería que se sortea compás por compás con
      la probabilidad medida de cada casilla (por eso no se repite idéntica),
    - el bajo toca la raíz del acorde: con golpes sorteados si se midió un patrón,
      si no, sostenido mientras dura el acorde,
    - los acordes, con golpes sorteados si se midió un patrón, si no, sostenidos.
    La huella no guarda melodías, voz ni samples."""
    azar = np.random.default_rng(semilla)
    desde = inicio_fragmento(ficha, compases)
    acordes = ficha['acordes_notas'][desde:desde + compases]
    while len(acordes) < compases:
        acordes = acordes + acordes
    acordes = acordes[:compases]
    ritmo = ficha['ritmo']
    prob = {i: probabilidades(ritmo[i]) for i in INSTRUMENTOS}

    lineas = [
        f"# loop espejo de {ficha['cancion']} (compases {desde + 1} a {desde + compases})",
        f"tempo {ficha['tempo']:.2f}",
        f'pasos {compases * 16}',
        'loop 0',
        '# paso pista duracion fuerza notas...',
    ]

    def golpes(instrumento):
        return [s for s in range(16) if azar.random() < prob[instrumento][s]]

    def largo_del_acorde(c):
        """Cuántos compases dura el acorde que empieza en c (hasta el final del loop)."""
        largo = 1
        while c + largo < compases and acordes[c + largo] == acordes[c]:
            largo += 1
        return largo

    for c in range(compases):
        raiz, calidad = acordes[c]
        base = c * 16
        empieza = c == 0 or acordes[c] != acordes[c - 1]

        if ficha['pulso_claro']:
            for s in golpes('bombo'):
                lineas.append(f'{base + s} bombo 1 {.75 + .25 * prob["bombo"][s]:.2f}')
            for s in golpes('clap'):
                lineas.append(f'{base + s} clap 1 {.6 + .3 * prob["clap"][s]:.2f}')
            for s in golpes('hihat'):
                pista = 'hihat_abierto' if s % 4 == 2 else 'hihat'
                lineas.append(f'{base + s} {pista} 1 {.35 + .4 * prob["hihat"][s]:.2f}')

        bajo = 36 + (raiz - 36) % 12
        if prob['bajo'].max() > 0:
            hits = golpes('bajo')
            for i, s in enumerate(hits):
                siguiente = hits[i + 1] if i + 1 < len(hits) else 16
                nota = bajo + (12 if i % 2 else 0)
                lineas.append(f'{base + s} bajo {max(1, min(2, siguiente - s))} {.75 + .25 * prob["bajo"][s]:.2f} {nota}')
        elif empieza:
            lineas.append(f'{base} bajo {16 * largo_del_acorde(c)} 0.7 {bajo}')

        notas = ' '.join(str(55 + (raiz + i - 55) % 12) for i in CALIDADES[calidad])
        if prob['acordes'].max() > 0:
            hits = golpes('acordes')
            for i, s in enumerate(hits):
                siguiente = hits[i + 1] if i + 1 < len(hits) else 16
                lineas.append(f'{base + s} acorde {max(1, min(4, siguiente - s))} {.75 + .25 * prob["acordes"][s]:.2f} {notas}')
        elif empieza:
            lineas.append(f'{base} acorde {16 * largo_del_acorde(c)} 0.8 {notas}')
    return '\n'.join(lineas) + '\n'


def fragmento_original(ficha, compases=16):
    """Los mismos compases de la canción original que usa cancion_espejo."""
    y, _ = librosa.load(ficha['archivo'], sr=SR, mono=True)
    segundos_compas = 240 / ficha['tempo']
    desde = inicio_fragmento(ficha, compases)
    a = int((ficha['inicio_primer_compas'] + desde * segundos_compas) * SR)
    b = int(a + compases * segundos_compas * SR)
    return y[a:b], SR


def graficar_ritmo(ritmo, titulo, eje=None):
    import matplotlib.pyplot as plt
    if eje is None:
        _, eje = plt.subplots(figsize=(12, 3))
    datos = np.array([ritmo[i] for i in INSTRUMENTOS])
    eje.imshow(datos, aspect='auto', cmap='magma', vmin=0, vmax=1)
    eje.set_yticks(range(len(INSTRUMENTOS)))
    eje.set_yticklabels(INSTRUMENTOS)
    eje.set_xticks(range(16))
    eje.set_xticklabels([str(i + 1) for i in range(16)])
    for y in range(datos.shape[0]):
        for x in range(16):
            eje.text(x, y, f'{datos[y, x]:.1f}', ha='center', va='center', fontsize=7,
                     color='white' if datos[y, x] < .6 else 'black')
    eje.set_xlabel('dieciseisavo del compás (1, 5, 9 y 13 son los beats)')
    eje.set_title(titulo)
    return eje


def graficar(ficha):
    import matplotlib.pyplot as plt
    figura, (arriba, abajo) = plt.subplots(2, 1, figsize=(12, 6), gridspec_kw={'height_ratios': [1.3, 1]})
    pulso = 'pulso claro' if ficha.get('pulso_claro') else 'sin pulso claro: su ritmo no entra al perfil'
    graficar_ritmo(ficha['ritmo'], f"{ficha['cancion']}: qué tan seguido hay golpe en cada casilla ({pulso})", arriba)
    abajo.plot(range(1, len(ficha['brillo']) + 1), ficha['brillo'], color='tab:orange')
    abajo.set_xlabel('compás')
    abajo.set_ylabel('brillo (0 a 1)')
    abajo.set_title('Brillo a lo largo de la canción (qué tan abierto está el "filtro")')
    figura.tight_layout()
    plt.show()
