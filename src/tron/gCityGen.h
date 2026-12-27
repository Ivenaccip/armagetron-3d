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

// 3D fork: the zones of the city.
//
// A zone is a square grid of cells with three floors to ride on: the streets, and roofs and
// decks 3 and 6 meters up. Low blocks are roofs one can ride on, towers are not. Ramps lead from
// the streets to the first floor and on to the second one, decks cross the streets.
//
// Every terrain has plans (see gCityGen.cpp), drawn like the buildings of the grid: axes, steps,
// the same thing on both sides. The seed picks one, turns or mirrors it and gives the towers
// their heights. The two halves mirror each other (half a turn), so duels are fair. The two
// rivals start close to each other, with a way up near by.
//
// The same terrain and seed always give the same zone, on every computer.

#include <string>
#include <vector>

namespace gCityGen
{
    enum Terrain
    {
        Alleys,     //!< narrow, winding streets, and as much of a town on the roofs
        Levels,     //!< terraces that climb to a summit
        Bridges,    //!< islands with bridges between them, over the streets
        Avenues,    //!< long straight streets, with bridges over them
        Plaza,      //!< a sunken square in the middle, with walks around and over it
        TerrainCount
    };

    enum Kind
    {
        Street,     //!< open ground
        Roof,       //!< a solid block to ride on
        Ramp,       //!< solid, from one floor to the next
        Tower       //!< solid, nobody gets up there
    };

    int const FloorHeight = 3;  //!< meters from floor to floor

    struct Cell
    {
        Kind kind = Street;
        int side = 0;       //!< ramps: the side it climbs to (0 north, 1 east, 2 south, 3 west)
        int floor = 0;      //!< roofs: 1 or 2; ramps: the floor it climbs to
        int decks = 0;      //!< decks over it: 1 on the first floor, 2 on the second one, 3 both
        int height = 0;     //!< of what is solid, in meters
        int lot = 0;        //!< towers: a number for each; cells with the same one are one tower
    };

    //! all coordinates are those of the default square map, 0 to 500
    struct Wall
    {
        double x0, y0, x1, y1;
        int height;
        int low;        //!< height of what is solid on the other side
        int inside;     //!< the cell of the building
        bool over;      //!< who is as high as the wall gets over it
        double top[2];  //!< how high it is at its ends: along a ramp it climbs with it, as a rail
        double foot[2]; //!< what is solid on the other side, at the ends

        bool Rail() const { return top[0] != top[1]; }
    };
    struct Start { double x, y; int dx, dy; };

    //! pieces of floor that do something to who rides over them (see eTerrainZone)
    enum PadKind
    {
        Turbo,      //!< speed, along the arrows
        Jump,       //!< throws riders onto a roof ahead, along the arrows
        Nitro,      //!< fills the nitro up
        Shield,     //!< the next wall of light breaks instead of the rider
        PadCount
    };
    double const RailHeight = .9;
    struct Pad
    {
        PadKind kind;
        double x, y;        //!< the middle
        int dx, dy;         //!< where it leads to
        int floor;          //!< 0 to 2
        int target;         //!< jumps: the floor they lead to
        double distance;    //!< jumps: how far ahead of the middle they land
        double Length() const { return kind == Turbo ? .9 : .34; }  //!< parts of a cell
        double Width() const { return kind == Turbo || kind == Jump ? .6 : .34; }
    };

    struct Zone
    {
        int size = 0;                   //!< cells per side, with the ring road
        double cell = 0;                //!< length of a cell
        std::vector< Cell > cells;      //!< row by row from the south west
        std::vector< Wall > walls;      //!< of the buildings
        Start starts[2];                //!< where the two rivals start
        std::vector< Pad > pads;        //!< the same ones for both sides
        std::string surfaces;           //!< roofs, decks, ramps, sunken ground and pads, in ARENA_SURFACES format

        Cell const & At( int x, int y ) const { return cells[ y * size + x ]; }
        bool Inside( int x, int y ) const { return x >= 0 && y >= 0 && x < size && y < size; }

        //! how far a deck is wide, as a part of the cell: narrower where it only goes straight on
        double DeckWidth( int x, int y, int floor, bool eastWest ) const;

        //! true if one can ride on that floor (1 or 2) in the cell, ramps not included
        bool HasFloor( int x, int y, int floor ) const;
    };

    Zone Generate( Terrain terrain, unsigned int seed );
}

#endif
