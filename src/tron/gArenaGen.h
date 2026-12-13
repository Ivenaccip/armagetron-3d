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

#ifndef ArmageTron_ARENAGEN_H
#define ArmageTron_ARENAGEN_H

// 3D fork: procedural arenas.
//
// The middle of the arena is a grid of cells. Every corner of the grid gets a
// level (-2 .. +2); neighbouring corners (diagonals included) differ by at most
// one level, so the terrain is continuous: hills and valleys are made of ramps
// and terraces, never of cliffs. Each cell becomes one flat or sloped quad, or
// two triangles; neighbouring cells on the same plane are merged. Hills are
// raised surfaces, valleys sunken ones. The border where the cycles spawn stays
// flat.
//
// The same seed always gives the same arena, on every computer.

#include <string>

namespace gArenaGen
{
    //! describes the generated arena in ARENA_SURFACES format (map coordinates
    //! of the default square map, 0 to 500)
    std::string Generate( unsigned int seed );
}

#endif
