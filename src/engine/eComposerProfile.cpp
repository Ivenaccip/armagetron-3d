/*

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
// Source: perfil v2 de 20 canciones

#include "eComposer.h"

namespace
{
// chord changes heard at least twice: from, to, how many times
eComposerProfile::Change const composerChanges[] = {
    { "bVImaj7", "iv7", 19 },
    { "i", "bVImaj7", 17 },
    { "bVII", "bVI", 15 },
    { "iv7", "bVImaj7", 14 },
    { "bVI", "bVII", 12 },
    { "IVmaj7", "bVImaj7", 11 },
    { "bIImaj7", "i", 11 },
    { "bVImaj7", "IVmaj7", 11 },
    { "bVImaj7", "i", 11 },
    { "i", "iv", 11 },
    { "bIIImaj7", "i", 10 },
    { "IV", "I", 9 },
    { "bVII", "I", 9 },
    { "i", "i7", 9 },
    { "i7", "i", 9 },
    { "I", "bVII", 8 },
    { "I", "bVImaj7", 8 },
    { "Imaj7", "bVImaj7", 8 },
    { "iv", "bIII", 8 },
    { "V", "i", 7 },
    { "i", "bVII", 7 },
    { "iv7", "i", 7 },
    { "Imaj7", "V7", 6 },
    { "V7", "Imaj7", 6 },
    { "bVI", "IV", 6 },
    { "bVImaj7", "Imaj7", 6 },
    { "i", "bIIImaj7", 6 },
    { "i", "iv7", 6 },
    { "iv", "bIIImaj7", 6 },
    { "iv7", "Imaj7", 6 },
    { "I", "iv", 5 },
    { "bIII", "bIImaj7", 5 },
    { "bVII", "IV", 5 },
    { "bVImaj7", "bVII", 5 },
    { "iv", "Imaj7", 5 },
    { "IV", "bVI", 4 },
    { "IV", "bVImaj7", 4 },
    { "IV", "i", 4 },
    { "V", "I", 4 },
    { "bIII", "V", 4 },
    { "bIIImaj7", "bVII", 4 },
    { "bVI", "iv", 4 },
    { "bVII", "bVImaj7", 4 },
    { "bVImaj7", "I", 4 },
    { "bVImaj7", "V", 4 },
    { "bVImaj7", "iv", 4 },
    { "iv", "bIImaj7", 4 },
    { "iv7", "I", 4 },
    { "v", "iv", 4 },
    { "I", "bVI", 3 },
    { "I", "iv7", 3 },
    { "I", "vi7", 3 },
    { "IV", "bIII", 3 },
    { "IV", "bVII", 3 },
    { "Imaj7", "i7", 3 },
    { "Imaj7", "iv7", 3 },
    { "V", "IV", 3 },
    { "bIII", "IV", 3 },
    { "bIIImaj7", "bIImaj7", 3 },
    { "bIImaj7", "bIIImaj7", 3 },
    { "i", "IV", 3 },
    { "i", "V", 3 },
    { "i", "bIImaj7", 3 },
    { "i7", "bVI", 3 },
    { "iv", "I", 3 },
    { "iv", "i", 3 },
    { "iv", "iv7", 3 },
    { "I", "Imaj7", 2 },
    { "I", "bIIImaj7", 2 },
    { "I", "i", 2 },
    { "I", "ii7", 2 },
    { "I", "v", 2 },
    { "I", "v7", 2 },
    { "I7", "Imaj7", 2 },
    { "I7", "bVII", 2 },
    { "I7", "i7", 2 },
    { "IV", "bIIImaj7", 2 },
    { "Imaj7", "iv", 2 },
    { "V", "vii", 2 },
    { "VIImaj7", "i7", 2 },
    { "bIII", "I", 2 },
    { "bIII", "i", 2 },
    { "bIIImaj7", "i7", 2 },
    { "bIIImaj7", "v", 2 },
    { "bVI", "V", 2 },
    { "bVII", "I7", 2 },
    { "bVII", "bIII", 2 },
    { "bVII", "i", 2 },
    { "bVII", "iv7", 2 },
    { "bVII7", "bVImaj7", 2 },
    { "bVIImaj7", "bVImaj7", 2 },
    { "bVImaj7", "IV", 2 },
    { "i", "I", 2 },
    { "i", "II7", 2 },
    { "i", "v", 2 },
    { "i7", "bVII7", 2 },
    { "i7", "iv", 2 },
    { "i7", "iv7", 2 },
    { "ii7", "V", 2 },
    { "iv7", "VIImaj7", 2 },
    { "iv7", "bIIImaj7", 2 },
    { "iv7", "bVI", 2 },
    { "iv7", "i7", 2 },
    { "v7", "IV", 2 },
    { "v7", "bVII", 2 },
    { "vi7", "I", 2 },
    { "vii", "bIIImaj7", 2 },
};

// chords from the most used down
char const * const composerMostUsed[] = {
    "i",
    "I",
    "Imaj7",
    "i7",
    "bVImaj7",
    "iv",
    "bVII",
    "iv7",
    "IV",
    "bVI",
    "bIIImaj7",
    "V",
    "bIII",
    "bIImaj7",
    "v",
    "I7",
    "IVmaj7",
    "Vmaj7",
    "II7",
    "V7",
    "bVII7",
    "bVIImaj7",
    "v7",
    "II",
    "vi7",
    "IV7",
    "VIImaj7",
    "ii7",
    "vii",
    "bIII7",
    "bvii7",
    "ii",
    "bII",
    "bVI7",
    "#iv7",
    "VII",
    "VImaj7",
    "bvii",
    "iii7",
    "vi",
};

// tempos of the songs with a clear beat
float const composerTempos[] = { 96.00f, 120.03f };
}

eComposerProfile const & eComposerProfile::Builtin()
{
    static eComposerProfile const profile = []()
    {
        eComposerProfile p;
        p.changes = composerChanges;
        p.changeCount = static_cast< int >( sizeof( composerChanges ) / sizeof( composerChanges[0] ) );
        p.bars[0] = 311; // a chord lasted one bar
        p.bars[1] = 210; // two bars
        p.bars[2] = 24; // four bars
        p.mostUsed = composerMostUsed;
        p.mostUsedCount = static_cast< int >( sizeof( composerMostUsed ) / sizeof( composerMostUsed[0] ) );
        p.tempos = composerTempos;
        p.tempoCount = static_cast< int >( sizeof( composerTempos ) / sizeof( composerTempos[0] ) );
        return p;
    }();
    return profile;
}
