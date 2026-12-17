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
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

***************************************************************************

*/

#ifndef ArmageTron_gTrain3D_H
#define ArmageTron_gTrain3D_H

#include "defs.h"

class ePlayerNetID;

// 3D fork, bots phase 3: training mode of the dedicated server.
//
// With TRAIN_SOCKET set, the dedicated server opens a Unix socket at that path, waits
// for a program (the Python side) to connect and then runs on a virtual clock: it never
// waits for real time, it simulates as fast as the computer allows, in step with Python.
// TRAIN_AGENTS of its bots are driven from Python instead of their AI.
//
// Every TRAIN_STEP seconds of game time the server sends what each of those bots sees
// (gObserve, 92 numbers) and what happened since the last step (alive, died, who got
// whom, end of round), then waits for one action per bot (gObserve::Action). The reward
// is not computed here: Python makes it from those facts, so it can change without
// recompiling. The message layout is described in gTrain3D.cpp.
namespace gTrain3D
{
    //! true when the training mode is on (dedicated server with TRAIN_SOCKET set)
    bool Active();

    //! before each frame of the dedicated server: connects to Python the first time,
    //! then moves the virtual clock forward to the next frame
    void BeforeFrame();

    //! after each frame: talks to Python when a decision is due or the round is over
    //! @param playing  true while a round is being played
    //! @param time     the current game time
    void AfterFrame( bool playing, REAL time );

    //! a cycle died (from gCycle::KillAt); hunter is the prey itself for a suicide
    void Death( ePlayerNetID const * prey, ePlayerNetID const * hunter );
}

#endif
