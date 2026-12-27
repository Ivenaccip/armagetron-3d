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

#ifndef ArmageTron_CITY3D_H
#define ArmageTron_CITY3D_H

// 3D fork: the war for the city. The city has nine zones, three by three; eight belong to the
// four sides (see gSide3D), the one in the middle to nobody. The player challenges a zone next
// to one of theirs and duels there with whoever holds it, first to win two rounds. The winner
// takes the zone; if the challenger loses, the rival takes the zone they came from. After every
// duel, another side attacks somewhere: the player has to defend their zones.
//
// Points earn units, in all local games. Units hire riders, who stay in a zone and ride along
// when it is defended or when the player attacks from there. The others have riders, too, and
// get more as the war goes on.
//
// Every zone has its own terrain (gCityGen); it stays the same all through a war, whoever holds
// it. The war is saved after every change (CITY_3D).

#include "defs.h"
#include "eCoord.h"
#include "gCityGen.h"
#include "rColor.h"
#include "tString.h"

#include <vector>

class eTeam;

namespace gCity3D
{
    //! true while a duel for a zone is played
    bool InDuel();

    //! the zone the arena is to be made of; null: a normal arena
    gCityGen::Zone const * Arena();

    //! color of the buildings and the rim, each part 0 to 1
    void ArenaColor( REAL rgb[3] );

    //! logarithm of the arena size in duels, like SP_SIZE_FACTOR
    REAL SizeFactor();

    //! how many ride in the duel: the player with their riders (0), or the rivals (1)
    int Riders( int team );

    //! what the player has to spend; -1: this is no game that earns units
    int Units();

    //! somebody crashed there, in arena units; z: height of the floor, negative: into a hole
    void Crash( eCoord const & pos, eCoord const & dir, REAL z, rColor const & color );

    //! what is left of crashes in the zone of the duel, the oldest first; not of this round.
    //! Coordinates of the zone, z in meters
    struct Mark { REAL x, y, z; REAL rgb[3]; };
    std::vector< Mark > Marks();

    //! what the screens in the city tell: about this zone, the duel and the latest of the war
    struct Page { tString text; REAL rgb[3]; };
    std::vector< Page > Pages();

    //! a round of the duel is over (winner null: draw). True if the duel is over, too
    bool RoundEnd( eTeam const * winner );

#ifndef DEDICATED
    //! shows the map and plays the war, until the player goes back
    void Play();
#endif
}

#endif
