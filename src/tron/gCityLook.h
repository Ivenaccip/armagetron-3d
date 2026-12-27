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

#ifndef ArmageTron_CITYLOOK_H
#define ArmageTron_CITYLOOK_H

// 3D fork: what the zones of the city (gCityGen) look like: buildings with windows, entrances
// and roofs, sidewalks and lines on the streets, screens with the news of the war (gCity3D) and
// what is left of earlier crashes. Nothing of it can be touched; cycles only run into the walls
// themselves (gWallRim).
//
// All windows are in three textures, one for each kind of building. Lights go on and off in
// the textures, so it does not matter how many windows there are. Next to a cycle, all windows
// light up for a moment.

#include "defs.h"
#include "eCoord.h"
#include "gCityGen.h"

#include <utility>
#include <vector>

class eCamera;

namespace gCityLook
{
    //! prepares the city for a new round. zone: null if the arena is none; multiplier: arena
    //! units per zone unit; rgb: color of the zone
    void Build( gCityGen::Zone const * zone, REAL multiplier, REAL const rgb[3] );

    //! moving lights: windows that go on and off, and light up next to cycles (CITY_LIGHTS_3D)
    bool & Lights();

#ifndef DEDICATED
    //! true if the city draws the walls of its buildings
    bool Shown();

    //! draws everything, after the arena walls
    void Render( eCamera const * cam );

    //! draws the pads and the shields, after the roofs; false if there is no city
    bool RenderPads( eCamera const * cam );

    //! the pads, for maps: the middle and the kind (gCityGen::PadKind), and the color of a kind
    std::vector< std::pair< eCoord, int > > Pads();
    void PadColor( int kind, REAL rgb[3] );

    //! the buildings from above, for maps: corners of rectangles, two by two
    std::vector< eCoord > const & Blocks();

    //! their color on maps
    void MapColor( REAL rgb[3] );
#endif
}

#endif
