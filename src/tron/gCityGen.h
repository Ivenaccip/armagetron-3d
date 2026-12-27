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

#ifndef ArmageTron_CITYGEN_H
#define ArmageTron_CITYGEN_H

// 3D fork: the zones of the city, made with Wave Function Collapse.
//
// First come the streets: a plan with straight streets and blocks between them, like in a real
// city; each terrain has its own way to lay them. Then the pieces.
//
// A zone is a square grid of pieces: buildings, streets (with the sides they leave through),
// open squares, decks on two floors, ramps and skyways. Every cell starts out as "any piece";
// one cell at a time gets one, and what can't stand next to it is taken off its neighbours.
// All terrains share the pieces and the rules, only how often each piece comes up differs.
// A ring road runs around every zone, everything open can be reached from it, and every deck
// has a ramp. The two halves mirror each other (half a turn), so duels are fair.
//
// The same terrain and seed always give the same zone, on every computer.

#include <string>
#include <vector>

namespace gCityGen
{
    enum Terrain
    {
        Alleys,     //!< narrow, winding streets between solid blocks
        Levels,     //!< streets on several floors
        Bridges,    //!< skyways between blocks, over the streets
        Avenues,    //!< long, wide, straight streets
        Plaza,      //!< a big sunken square in the middle
        TerrainCount
    };

    enum Kind
    {
        Building,   //!< solid
        Square,     //!< open ground
        Street,     //!< open ground, leaves only through some sides
        Deck,       //!< floor above the ground
        Bridge,     //!< narrow deck
        Ramp
    };

    struct Cell
    {
        Kind kind = Square;
        int side = 0;       //!< ramps: the side it climbs to; bridges: a side it ends at (0 north, 1 east, 2 south, 3 west)
        int floor = 0;      //!< decks and bridges: 1 or 2; ramps: the floor it climbs to
        int height = 0;     //!< buildings, in meters
        int lot = 0;        //!< buildings: a number for each; cells with the same one are one building
    };

    //! all coordinates are those of the default square map, 0 to 500
    struct Wall  { double x0, y0, x1, y1; int height; int inside; };   //!< inside: the cell of the building
    struct Start { double x, y; int dx, dy; };

    struct Zone
    {
        int size = 0;                   //!< cells per side, with the ring road
        double cell = 0;                //!< length of a cell
        std::vector< Cell > cells;      //!< row by row from the south west
        std::vector< Wall > walls;      //!< of the buildings
        Start starts[2];                //!< where the two rivals start
        std::string surfaces;           //!< decks, bridges, ramps and sunken ground, in ARENA_SURFACES format

        Cell const & At( int x, int y ) const { return cells[ y * size + x ]; }
        int Count( Kind kind ) const;
    };

    Zone Generate( Terrain terrain, unsigned int seed );
}

#endif
