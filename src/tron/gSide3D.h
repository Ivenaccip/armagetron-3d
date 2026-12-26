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

#ifndef ArmageTron_gSide3D_H
#define ArmageTron_gSide3D_H

// 3D fork: the sides. Before a local game, the player picks a color; each one has a power on
// the jump key, paid with nitro:
//   blue    jumps
//   red     throws a ball that breaks the first wall in its way
//   green   makes its walls grow so high that nobody can jump over them, for some seconds
//   orange  throws a ring that takes a piece of the floor away, for some seconds
// The rivals get the opposite color, or in a duel for a zone of the city, their own. Without sides (SIDES_3D 0, tutorials, network games, no
// two teams) everybody jumps, as before.

#include "defs.h"

class gCycle;
class ePlayerNetID;

namespace gSide3D
{
    enum Side { None = -1, Blue, Red, Green, Orange, Count };

    //! true if the player is to pick a side before a local game (SIDES_3D)
    bool Enabled();

    //! from now on, these two fight each other (rival None: neutral cycles, white and with the
    //! same power), whatever the player picked, until EndDuel
    void StartDuel( Side mine, Side rival );
    void EndDuel();

    //! color of the cycles, each part 0 to 1; None: gray
    void TeamColor( Side side, REAL rgb[3] );

    //! what to call it (a language string)
    char const * Name( Side side );

    //! puts the sides in play, or not: team colors and the button on the screen
    void Apply( bool inPlay );

    //! the side a cycle fights for; None without sides
    Side Of( gCycle const & cycle );

    //! true if the jump key of this cycle is for jumping
    bool MayJump( gCycle const & cycle );

    //! true while a local game with sides runs
    bool InPlay();

    //! uses the power of the cycle's side, if there is enough nitro (not for jumps)
    void UsePower( gCycle & cycle );

    //! lets a bot use the power of its side if that helps right now. luck: a random number in
    //! [0, 1]. Returns true if it did. Then, it should turn that way now (-1 left, 1 right,
    //! 0: straight on), and not think about turning again for the next 'wait' seconds.
    bool BotPower( gCycle & cycle, REAL luck, int & turn, REAL & wait );

    //! the player with this ID, if it is an enemy of the cycle that fell into their pit
    ePlayerNetID * PitMaker( gCycle const & cycle, int id );

#ifndef DEDICATED
    //! lets the player pick a side; false if they went back
    bool Choose();

    //! the side picked last
    Side Picked();
#endif
}

#endif
