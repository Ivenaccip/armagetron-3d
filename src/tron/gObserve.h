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

#ifndef ArmageTron_OBSERVE_H
#define ArmageTron_OBSERVE_H

// 3D fork: what a bot sees (phase 2 of the RL bots).
//
// gObserve::Observe() packs what a cycle can see into a fixed list of numbers,
// most of them between -1 and 1. The same function feeds the game diary, the
// training (phase 3) and, later, the bots inside the game (phase 5), so all three
// see exactly the same thing. It only reads the game state.
//
// Layout of the list (gObserve::Size numbers, see Name() for each one):
//   32  rays: 16 directions, the first straight ahead, then counterclockwise
//       (index 4 is left, 8 behind, 12 right). For each: distance to the first
//       thing that kills the cycle if it drove straight that way (a wall at the
//       height it would be at, or the void), divided by RayRange; and 1 if that
//       wall belongs to an enemy, 0 otherwise.
//   16  floor probes: 8 directions (every second ray), 10 and 30 units away: how
//       much higher (+) or lower (-) the cycle would be there, divided by 10,
//       between -0.95 and 0.95; -1 means it falls into the void before that.
//    8  ceiling probes: 8 directions, 10 units away: free height up to the next
//       deck above, divided by 10 (1: nothing above).
//   12  the cycle itself: speed, height, rubber used, braking, brake energy,
//       nitro, in the air, drifting, upside down, time left upside down, slope
//       ahead, free height above.
//    2  traps: under the cycle and 10 units ahead: seconds until the floor
//       opens, divided by 5 (0: open now, 1: safe).
//    8  the nearest special piece of track ahead (60 units): kind (boost, launch
//       pad, gravity pad), where it is (ahead, to the left), how well it points
//       our way, a boost being on and when it switches.
//   12  the two nearest enemies: there or not, where (ahead, to the left,
//       above) and where they drive to (in the cycle's own frame).
//    2  teammates and enemies still alive, divided by 8.
//
// Rays and probes follow the terrain the way the cycle does (gCycle::PathProfile3D):
// up and down ramps, off the edge of a deck down to what is below. A trail on the
// floor below a deck does not show up, a trail at the top of a ramp does.

#include "defs.h"
#include "eCoord.h"

#include <iosfwd>
#include <vector>

class gCycle;

//! the heights a cycle would have driving straight on from where it is
//! (filled by gCycle::PathProfile3D)
struct gPath3D
{
    //! between distances from and to along the path, the height is a x + b y + c
    struct Piece
    {
        REAL from, to, a, b, c;
    };

    eCoord start;                //!< where the path starts
    eCoord dir;                  //!< which way it goes (unit length)
    std::vector< Piece > pieces; //!< in order of distance
    REAL end = 0;                //!< how far the path was followed
    REAL voidAt = -1;            //!< distance where it falls into the void (-1: never)

    //! starts over at start, going along dir, to be followed up to end
    void Reset( eCoord const & start, eCoord const & dir, REAL end );

    //! appends a piece
    void Add( REAL from, REAL to, REAL a, REAL b, REAL c );

    //! height of the path at the given distance (beyond the end: the last height)
    REAL ZAt( REAL distance ) const;
};

namespace gObserve
{
    int const Rays          = 16;   //!< rays around the cycle
    int const Probes        = 8;    //!< directions of the floor and ceiling probes
    int const RayValues     = Rays * 2;
    int const FloorValues   = Probes * 2;
    int const CeilingValues = Probes;
    int const SelfValues    = 12;
    int const TrapValues    = 2;
    int const PieceValues   = 8;
    int const Enemies       = 2;
    int const EnemyValues   = 6;
    int const TeamValues    = 2;

    //! how many numbers Observe() writes
    int const Size = RayValues + FloorValues + CeilingValues + SelfValues + TrapValues
                   + PieceValues + Enemies * EnemyValues + TeamValues;

    REAL const RayRange    = 150; //!< how far the rays look
    REAL const ProbeNear   = 10;  //!< distance of the near floor and ceiling probes
    REAL const ProbeFar    = 30;  //!< distance of the far floor probes
    REAL const PieceRange  = 60;  //!< how far away special pieces of track are noticed

    //! what a bot can do at each decision (phase 3 on)
    enum Action
    {
        Straight,   //!< keep going
        Left,       //!< turn left
        Right,      //!< turn right
        Brake,      //!< brake
        Jump,       //!< jump (holding the key only shows the preview, so one action is enough)
        DriftLeft,  //!< turn left while drifting (cuts the corner)
        DriftRight, //!< turn right while drifting
        ActionCount
    };

    //! short name of an action (Spanish, as in the diary)
    char const * ActionName( int action );

    //! short name of number i of the list (Spanish, as in the diary)
    char const * Name( int i );

    //! everything Observe() measures
    struct Result
    {
        float values[ Size ];         //!< the list for the bots
        REAL  rayDistance[ Rays ];    //!< ray distances, in map units
        char  rayType[ Rays ];        //!< what each ray hit: p own wall, c teammate, e enemy, b rim, v void, - nothing
        REAL  enemyDistance;          //!< flat distance to the nearest enemy on about the same deck (1E+30: none)
    };

    //! measures what the cycle sees at the given game time; only reads the game state
    void Observe( gCycle * cycle, REAL time, Result & result );

    //! makes the cycle do one action, the same way for the training (phase 3) and the trained
    //! bots in the game (phase 5): braking is held until the next action, a jump is a press
    //! and release, a drift is a turn with the drift key held
    void Apply( gCycle * cycle, int action );

    //! writes a readable report of what the cycle sees (console command OBSERVE_3D)
    void Describe( gCycle * cycle, REAL time, std::ostream & out );
}

#endif
