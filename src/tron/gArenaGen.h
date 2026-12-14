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
// Built from a few kinds of structures: plateaus on the first floor (some with a
// second floor on top), bridges over the ground (some with a gap to jump), two
// floor buildings and valleys. Rules: the map is symmetric (four quarter turns or
// a half turn), it has two or three floors (ground, 3 and 6 high), every deck can
// be reached by a ramp, structures keep apart, and ramps keep off the lanes where
// cycles spawn. Walkways on the first floor join every structure to the middle
// (or to one already joined), so the floors form one network. Traps: holes in the
// ground that open into the void from time to time, or a piece of walkway that
// drops away; they blink red before opening. Every ramp up to the second floor has
// at least 36 of straight first floor (or walkway) in its lane before its foot.
// Special pieces of track, one of each per part where they fit: a boost strip on a
// walkway that switches on and off, a launch pad on the ground that throws cycles
// onto a deck ahead, and a pad under a big deck where gravity turns around and the
// cycles ride upside down under the deck for a few seconds.
//
// The same seed always gives the same arena, on every computer.

#include <string>

namespace gArenaGen
{
    //! describes the generated arena in ARENA_SURFACES format (map coordinates
    //! of the default square map, 0 to 500)
    //! if summary is given, it gets a short description of the arena
    //! pieces: add special pieces of track (boost strips, launch pads, gravity pads);
    //! they don't change the rest of the arena
    std::string Generate( unsigned int seed, std::string * summary = nullptr, bool pieces = true );
}

#endif
