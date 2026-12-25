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

#ifndef ArmageTron_PLAYLOG_H
#define ArmageTron_PLAYLOG_H

// 3D fork: game diary. Writes one JSON object per line to
// <var dir>/partidas/YYYY-MM-DD.jsonl: round starts and ends, deaths, the
// actions of the logged cycles (turns, brake, jumps) and a snapshot of each
// logged cycle ten times a second (position, height, speed, rubber, nitro,
// 16 rays measuring the distance to the nearest wall around it and "obs", the
// list of numbers a bot sees, from gObserve).
//
// PLAYER_LOG (default on) logs the local human players; PLAYER_LOG_BOTS also
// logs the AI players (useful on a headless server to collect data fast).
// Nothing is written while a recording is played back.
//
// The diary only reads the game state; it never changes the simulation.

#include "defs.h"

class gCycle;
class eTeam;
class ePlayerNetID;

namespace gPlayLog
{
    //! true if this cycle's actions and snapshots go into the diary
    bool Logs( gCycle const * cycle );

    //! a new match starts (a match is a series of rounds)
    void MatchStart();

    //! a new round starts
    void RoundStart();

    //! the round ended: team won (nullptr: draw) at the given game time
    void RoundEnd( eTeam const * winner, REAL time );

    //! called every simulation step of a cycle; writes snapshots and brake changes
    void Step( gCycle * cycle );

    //! a logged cycle turned (dir: -1 left, +1 right)
    void Turn( gCycle const * cycle, REAL time, int dir, bool drift );

    //! a logged cycle jumped
    void Jump( gCycle const * cycle, REAL time );

    //! a cycle used the power of its side
    void Power( gCycle const * cycle, REAL time, char const * power );

    //! a cycle died; hunter is the player that gets the frag (itself for suicides)
    void Death( gCycle const * cycle, REAL time, ePlayerNetID const * hunter );
}

#endif
