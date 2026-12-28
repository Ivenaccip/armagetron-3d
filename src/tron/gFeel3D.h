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

#ifndef ArmageTron_FEEL3D_H
#define ArmageTron_FEEL3D_H

#include "defs.h"
#include "tString.h"

#include <vector>

class tOutput;

//! 3D fork: what the player at this device feels and is told while riding: vibration, and short
//! notices whose color says what kind of news it is
namespace gFeel3D
{
    enum Kind
    {
        Good,   //!< green: well done
        Power,  //!< light blue: got or used something
        Rival,  //!< orange: a rival is after the player
        Danger, //!< red: act now, or it is too late already
        KindCount
    };

    //! shows a short notice. side: where it comes from, 1 left, -1 right, 0 both edges of the screen
    void Notice( tOutput const & text, Kind kind, int side = 0, REAL seconds = .9 );

    struct Shown
    {
        tString text;
        Kind kind;
        int side;
        REAL alpha; //!< 1, and down to 0 when it goes
    };
    std::vector< Shown > Notices();       //!< the ones to draw now, the newest first
    void Color( Kind kind, REAL rgb[3] );

    enum Buzz
    {
        Brush,  //!< riding close to a wall
        Tick,   //!< a turn
        Bump,   //!< landing, pads, a drift
        Crash
    };
    void Vibrate( Buzz buzz );
    int & Strength();       //!< HAPTICS_3D: 0 off, 1 soft, 2 normal
}

#endif
