"""Convierte un perfil de estilo (perfil_estilo.json, de huella.py) en el perfil que
el juego trae de fábrica: src/engine/eComposerProfile.cpp.

El compositor del juego (src/engine/eComposer.cpp) usa del perfil solo los cambios de
acorde que pasaron al menos dos veces, cuántos compases duró cada acorde, los acordes
más usados y el tempo de las canciones con batería. Para cambiar la música que compone
el juego, genera otro perfil con la huella, corre esto y vuelve a compilar:

    python3 batch/fork3d/perfil_a_cpp.py perfil_estilo.json src/engine/eComposerProfile.cpp
"""

import json
import sys

ENCABEZADO = '''/*

*************************************************************************

ArmageTron -- Just another Tron Lightcycle Game in 3D.
Copyright (C) 2000  Manuel Moos (manuel@moosnet.de)

**************************************************************************

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.

***************************************************************************

*/

// 3D fork: the style profile the composer uses unless told otherwise (see eComposer.h).
// Made by batch/fork3d/perfil_a_cpp.py from a perfil_estilo.json of batch/fork3d/huella.py;
// change it by running that script again rather than by hand.
// Source: {fuente}
'''


def cadena_c(texto):
    return '"' + texto.replace('\\', '\\\\').replace('"', '\\"') + '"'


def convertir(perfil, fuente):
    cambios = [(clave.split(' -> '), veces) for clave, veces in perfil.get('cambios', {}).items() if veces >= 2]
    duraciones = perfil.get('duracion_acordes_compases', {})
    barras = [int(duraciones.get(str(d), 0)) for d in (1, 2, 4)]
    usados = list(perfil.get('acordes_mas_usados', {}))
    tempos = [float(t) for t in perfil.get('tempo_canciones_ritmo', [])]

    lineas = [ENCABEZADO.replace('{fuente}', fuente), '#include "eComposer.h"', '', 'namespace', '{']
    lineas.append('// chord changes heard at least twice: from, to, how many times')
    lineas.append('eComposerProfile::Change const composerChanges[] = {')
    for (a, b), veces in cambios:
        lineas.append(f'    {{ {cadena_c(a)}, {cadena_c(b)}, {int(veces)} }},')
    lineas.append('};')
    lineas.append('')
    lineas.append('// chords from the most used down')
    lineas.append('char const * const composerMostUsed[] = {')
    for g in usados:
        lineas.append(f'    {cadena_c(g)},')
    lineas.append('};')
    lineas.append('')
    lineas.append('// tempos of the songs with a clear beat')
    lineas.append('float const composerTempos[] = { ' + ', '.join(f'{t:.2f}f' for t in tempos or [122.0]) + ' };')
    lineas.append('}')
    lineas.append('')
    lineas.append('eComposerProfile const & eComposerProfile::Builtin()')
    lineas.append('{')
    lineas.append('    static eComposerProfile const profile = []()')
    lineas.append('    {')
    lineas.append('        eComposerProfile p;')
    lineas.append('        p.changes = composerChanges;')
    lineas.append('        p.changeCount = static_cast< int >( sizeof( composerChanges ) / sizeof( composerChanges[0] ) );')
    lineas.append(f'        p.bars[0] = {barras[0]}; // a chord lasted one bar')
    lineas.append(f'        p.bars[1] = {barras[1]}; // two bars')
    lineas.append(f'        p.bars[2] = {barras[2]}; // four bars')
    lineas.append('        p.mostUsed = composerMostUsed;')
    lineas.append('        p.mostUsedCount = static_cast< int >( sizeof( composerMostUsed ) / sizeof( composerMostUsed[0] ) );')
    lineas.append('        p.tempos = composerTempos;')
    lineas.append('        p.tempoCount = static_cast< int >( sizeof( composerTempos ) / sizeof( composerTempos[0] ) );')
    lineas.append('        return p;')
    lineas.append('    }();')
    lineas.append('    return profile;')
    lineas.append('}')
    return '\n'.join(lineas) + '\n', len(cambios)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit('uso: perfil_a_cpp.py perfil_estilo.json eComposerProfile.cpp')
    with open(sys.argv[1], encoding='utf-8') as archivo:
        perfil = json.load(archivo)
    canciones = perfil.get('canciones_armonia') or perfil.get('canciones') or []
    fuente = f"perfil v{perfil.get('version', 1)} de {len(canciones)} canciones"
    texto, n = convertir(perfil, fuente)
    with open(sys.argv[2], 'w', encoding='utf-8') as archivo:
        archivo.write(texto)
    print(f'{sys.argv[2]}: {n} cambios de acorde')
