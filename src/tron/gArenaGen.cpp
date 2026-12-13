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

#include "gArenaGen.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace
{
    // the default square map goes from 0 to 500; everything is built around its middle
    const int s_center = 250;
    const int s_margin = 40;      // keep away from the rim walls
    const int s_floor1 = 3;       // height of the first floor
    const int s_floor2 = 6;       // height of the second floor
    const int s_run    = 36;      // length of a ramp climbing one floor (slope 3/36, under 0.1)
    const int s_runway = 16;      // free ground in front of the foot of a ramp
    const int s_gap    = 24;      // free space between structures, so they never pile up
    const int s_jumpGap = 12;     // gap in a bridge that has to be jumped (a jump flies about 16)

    // small deterministic random generator (xorshift), the same on every computer
    class Random
    {
    public:
        explicit Random( unsigned int seed ): state_( seed ? seed : 0x9e3779b9u )
        {
            for ( int i = 0; i < 4; ++i )
            {
                Next();
            }
        }

        unsigned int Next()
        {
            state_ ^= state_ << 13;
            state_ ^= state_ >> 17;
            state_ ^= state_ << 5;
            return state_;
        }

        //! integer in [low, high]
        int Range( int low, int high )
        {
            return high > low ? low + static_cast< int >( Next() % static_cast< unsigned int >( high - low + 1 ) ) : low;
        }

        //! true with the given chance in percent
        bool Chance( int percent )
        {
            return Range( 0, 99 ) < percent;
        }

    private:
        unsigned int state_;
    };

    struct Corner { int x, y; double z; };
    typedef std::vector< Corner > Surface;

    struct Rect
    {
        int x0, y0, x1, y1;

        bool Overlaps( Rect const & o, int gap ) const
        {
            return x0 < o.x1 + gap && o.x0 < x1 + gap && y0 < o.y1 + gap && o.y0 < y1 + gap;
        }
    };

    //! a structure: its surfaces, the ground it covers (ramps and their runways) and the
    //! space its decks take above the ground (cycles can drive under decks)
    struct Module
    {
        std::vector< Surface > surfaces;
        std::vector< Rect > footprint;  //!< ground it covers
        std::vector< Rect > overhead;   //!< decks above the ground
        bool secondFloor = false;

        void Add( Module const & o )
        {
            surfaces.insert( surfaces.end(), o.surfaces.begin(), o.surfaces.end() );
            footprint.insert( footprint.end(), o.footprint.begin(), o.footprint.end() );
            overhead.insert( overhead.end(), o.overhead.begin(), o.overhead.end() );
            secondFloor = secondFloor || o.secondFloor;
        }

        void Deck( Rect const & r, double z )
        {
            surfaces.push_back( { { r.x0, r.y0, z }, { r.x1, r.y0, z }, { r.x1, r.y1, z }, { r.x0, r.y1, z } } );
        }

        // a ramp on the rectangle r, low (z0) on side 'low' (0: south, 1: east, 2: north, 3: west),
        // high (z1) on the opposite side
        void Ramp( Rect const & r, int low, double z0, double z1 )
        {
            auto h = [&]( int x, int y ) -> double
            {
                switch ( low )
                {
                case 0:  return y == r.y0 ? z0 : z1;
                case 1:  return x == r.x1 ? z0 : z1;
                case 2:  return y == r.y1 ? z0 : z1;
                default: return x == r.x0 ? z0 : z1;
                }
            };
            surfaces.push_back( { { r.x0, r.y0, h( r.x0, r.y0 ) }, { r.x1, r.y0, h( r.x1, r.y0 ) },
                                  { r.x1, r.y1, h( r.x1, r.y1 ) }, { r.x0, r.y1, h( r.x0, r.y1 ) } } );
        }

        // a ramp from the ground up to a deck edge, going out of side 'side' of deck d
        // (0: south, 1: east, 2: north, 3: west); the ramp is width wide, centered at 'at'
        void GroundRamp( Rect const & d, int side, int at, int width, double z )
        {
            int run = static_cast< int >( s_run * z / s_floor1 );
            Rect r, runway;
            int half = width / 2;
            switch ( side )
            {
            case 0:  r = { at - half, d.y0 - run, at + half, d.y0 }; runway = { r.x0, r.y0 - s_runway, r.x1, r.y0 }; Ramp( r, 0, 0, z ); break;
            case 1:  r = { d.x1, at - half, d.x1 + run, at + half }; runway = { r.x1, r.y0, r.x1 + s_runway, r.y1 }; Ramp( r, 1, 0, z ); break;
            case 2:  r = { at - half, d.y1, at + half, d.y1 + run }; runway = { r.x0, r.y1, r.x1, r.y1 + s_runway }; Ramp( r, 2, 0, z ); break;
            default: r = { d.x0 - run, at - half, d.x0, at + half }; runway = { r.x0 - s_runway, r.y0, r.x0, r.y1 }; Ramp( r, 3, 0, z ); break;
            }
            footprint.push_back( r );
            footprint.push_back( runway );
        }
    };

    // the twelve spawn points of the default map and where the cycles drive first
    struct Spawn { int x, y, dx, dy; };
    const Spawn s_spawns[] =
    {
        { 255, 50, 0, 1 }, { 245, 450, 0, -1 }, { 50, 245, 1, 0 }, { 450, 255, -1, 0 },
        { 305, 100, 0, 1 }, { 195, 400, 0, -1 }, { 100, 195, 1, 0 }, { 400, 305, -1, 0 },
        { 205, 100, 0, 1 }, { 295, 400, 0, -1 }, { 100, 295, 1, 0 }, { 400, 205, -1, 0 },
    };

    // ground the cycles need right after spawning
    std::vector< Rect > SpawnLanes()
    {
        std::vector< Rect > lanes;
        for ( auto const & s: s_spawns )
        {
            int ex = s.x + s.dx * 70, ey = s.y + s.dy * 70;
            lanes.push_back( { std::min( s.x, ex ) - 18, std::min( s.y, ey ) - 18, std::max( s.x, ex ) + 18, std::max( s.y, ey ) + 18 } );
        }
        return lanes;
    }

    // rotations about the middle of the map
    Corner Rotate( Corner c, int quarter )
    {
        for ( int i = 0; i < quarter; ++i )
        {
            c = { 2 * s_center - c.y, c.x, c.z };
        }
        return c;
    }

    // ---- structures ----

    // a deck on the first floor with one or two ramps from the ground; sometimes with a
    // second floor on top, reached by a ramp that runs on the first floor
    Module Plateau( Random & random, Rect const & d, bool secondFloor )
    {
        Module m;
        m.Deck( d, s_floor1 );
        m.overhead.push_back( d );

        int w = d.x1 - d.x0, h = d.y1 - d.y0;
        bool alongX = w >= h;
        int length = alongX ? w : h, across = alongX ? h : w;

        // the second floor sits at one end of the first one
        int topEnd = -1; // side of the first floor the second floor is on
        int a = std::min( random.Range( 26, 36 ), length - s_run - 12 );
        if ( secondFloor && a >= 22 && across >= 34 )
        {
            int b = std::min( random.Range( 24, 32 ), across - 10 ), rw = std::min( random.Range( 14, 18 ), b - 6 );
            bool atEnd = random.Chance( 50 );
            if ( alongX )
            {
                int yc = ( d.y0 + d.y1 ) / 2;
                Rect top = atEnd ? Rect{ d.x1 - 6 - a, yc - b / 2, d.x1 - 6, yc + b / 2 } : Rect{ d.x0 + 6, yc - b / 2, d.x0 + 6 + a, yc + b / 2 };
                Rect ramp = atEnd ? Rect{ top.x0 - s_run, yc - rw / 2, top.x0, yc + rw / 2 } : Rect{ top.x1, yc - rw / 2, top.x1 + s_run, yc + rw / 2 };
                m.Deck( top, s_floor2 );
                m.Ramp( ramp, atEnd ? 3 : 1, s_floor1, s_floor2 );
                topEnd = atEnd ? 1 : 3;
            }
            else
            {
                int xc = ( d.x0 + d.x1 ) / 2;
                Rect top = atEnd ? Rect{ xc - b / 2, d.y1 - 6 - a, xc + b / 2, d.y1 - 6 } : Rect{ xc - b / 2, d.y0 + 6, xc + b / 2, d.y0 + 6 + a };
                Rect ramp = atEnd ? Rect{ xc - rw / 2, top.y0 - s_run, xc + rw / 2, top.y0 } : Rect{ xc - rw / 2, top.y1, xc + rw / 2, top.y1 + s_run };
                m.Deck( top, s_floor2 );
                m.Ramp( ramp, atEnd ? 0 : 2, s_floor1, s_floor2 );
                topEnd = atEnd ? 2 : 0;
            }
            m.secondFloor = true;
        }

        // ramps from the ground: one, or two on neighbouring sides (not under the second floor)
        int first = random.Range( 0, 3 );
        if ( first == topEnd )
        {
            first = ( first + 2 ) % 4;
        }
        int count = random.Chance( 55 ) ? 2 : 1;
        for ( int k = 0; k < count; ++k )
        {
            int side = ( first + k * ( random.Chance( 50 ) ? 1 : 3 ) ) % 4;
            if ( k > 0 && side == topEnd )
            {
                side = ( side + 2 ) % 4;
            }
            if ( k > 0 && side == first )
            {
                break;
            }
            bool horizontalSide = side == 0 || side == 2;
            int sideLength = horizontalSide ? w : h;
            int width = std::min( random.Range( 16, 24 ), sideLength - 10 );
            int lo = ( horizontalSide ? d.x0 : d.y0 ) + 5 + width / 2;
            int hi = ( horizontalSide ? d.x1 : d.y1 ) - 5 - width / 2;
            m.GroundRamp( d, side, random.Range( lo, hi ), width, s_floor1 );
        }
        return m;
    }

    // a bridge over the ground: ramp up, deck, ramp down; on the first floor sometimes with
    // a gap to jump. (x0, y0) is the corner where the first ramp starts.
    Module Overpass( Random & random, int x0, int y0, bool alongX, int span, int width, int floorLevel )
    {
        Module m;
        double z = floorLevel == 2 ? s_floor2 : s_floor1;
        int run = s_run * floorLevel;
        bool gap = floorLevel == 1 && span >= 50 && random.Chance( 35 );

        Rect deck = alongX ? Rect{ x0 + run, y0, x0 + run + span, y0 + width }
                           : Rect{ x0, y0 + run, x0 + width, y0 + run + span };
        if ( gap )
        {
            if ( alongX )
            {
                int mid = ( deck.x0 + deck.x1 ) / 2;
                m.Deck( { deck.x0, deck.y0, mid - s_jumpGap / 2, deck.y1 }, z );
                m.Deck( { mid + s_jumpGap / 2, deck.y0, deck.x1, deck.y1 }, z );
            }
            else
            {
                int mid = ( deck.y0 + deck.y1 ) / 2;
                m.Deck( { deck.x0, deck.y0, deck.x1, mid - s_jumpGap / 2 }, z );
                m.Deck( { deck.x0, mid + s_jumpGap / 2, deck.x1, deck.y1 }, z );
            }
        }
        else
        {
            m.Deck( deck, z );
        }
        m.overhead.push_back( deck );

        Rect up, down;
        if ( alongX )
        {
            up   = { x0, y0, deck.x0, y0 + width };
            down = { deck.x1, y0, deck.x1 + run, y0 + width };
            m.Ramp( up, 3, 0, z );
            m.Ramp( down, 1, 0, z );
            m.footprint.push_back( { up.x0 - s_runway, up.y0, up.x1, up.y1 } );
            m.footprint.push_back( { down.x0, down.y0, down.x1 + s_runway, down.y1 } );
        }
        else
        {
            up   = { x0, y0, x0 + width, deck.y0 };
            down = { x0, deck.y1, x0 + width, deck.y1 + run };
            m.Ramp( up, 0, 0, z );
            m.Ramp( down, 2, 0, z );
            m.footprint.push_back( { up.x0, up.y0 - s_runway, up.x1, up.y1 } );
            m.footprint.push_back( { down.x0, down.y0, down.x1, down.y1 + s_runway } );
        }
        m.secondFloor = floorLevel == 2;
        return m;
    }

    // an overpass centered on (cx, cy)
    Module CenteredOverpass( Random & random, int cx, int cy, bool alongX, int span, int width, int floorLevel )
    {
        int half = s_run * floorLevel + span / 2;
        return alongX ? Overpass( random, cx - half, cy - width / 2, true, span, width, floorLevel )
                      : Overpass( random, cx - width / 2, cy - half, false, span, width, floorLevel );
    }

    // a valley: a floor below the ground and four ramps down to it
    Module Bowl( int x0, int y0, int size, int run, double depth )
    {
        Module m;
        int x1 = x0 + size, y1 = y0 + size;
        int ix0 = x0 + run, iy0 = y0 + run, ix1 = x1 - run, iy1 = y1 - run;
        double d = -depth;
        m.surfaces.push_back( { { ix0, iy0, d }, { ix1, iy0, d }, { ix1, iy1, d }, { ix0, iy1, d } } );
        m.surfaces.push_back( { { x0, y0, 0 }, { x1, y0, 0 }, { ix1, iy0, d }, { ix0, iy0, d } } );
        m.surfaces.push_back( { { x1, y0, 0 }, { x1, y1, 0 }, { ix1, iy1, d }, { ix1, iy0, d } } );
        m.surfaces.push_back( { { x1, y1, 0 }, { x0, y1, 0 }, { ix0, iy1, d }, { ix1, iy1, d } } );
        m.surfaces.push_back( { { x0, y1, 0 }, { x0, y0, 0 }, { ix0, iy0, d }, { ix0, iy1, d } } );
        m.footprint.push_back( { x0, y0, x1, y1 } );
        return m;
    }

    // ---- pieces for the middle of the map (symmetric on their own) ----

    // two bridges crossing over each other: one on the first floor, one on the second
    Module Interchange( Random & random )
    {
        Module m;
        bool firstAlongX = random.Chance( 50 );
        m.Add( CenteredOverpass( random, s_center, s_center, firstAlongX, random.Range( 60, 90 ), random.Range( 18, 22 ), 1 ) );
        m.Add( CenteredOverpass( random, s_center, s_center, !firstAlongX, random.Range( 40, 60 ), random.Range( 16, 20 ), 2 ) );
        return m;
    }

    // a two floor tower: four ramps from the ground, four more on the first floor up to the second
    Module Tower( Random & random )
    {
        Module m;
        int half1 = 66, half2 = random.Range( 18, 22 ), rw = random.Range( 16, 22 ), rw2 = 14;
        Rect d1 = { s_center - half1, s_center - half1, s_center + half1, s_center + half1 };
        Rect d2 = { s_center - half2, s_center - half2, s_center + half2, s_center + half2 };
        m.Deck( d1, s_floor1 );
        m.Deck( d2, s_floor2 );
        m.overhead.push_back( d1 );
        for ( int side = 0; side < 4; ++side )
        {
            m.GroundRamp( d1, side, s_center, rw, s_floor1 );
        }
        m.Ramp( { s_center - rw2 / 2, d2.y0 - s_run, s_center + rw2 / 2, d2.y0 }, 0, s_floor1, s_floor2 );
        m.Ramp( { d2.x1, s_center - rw2 / 2, d2.x1 + s_run, s_center + rw2 / 2 }, 1, s_floor1, s_floor2 );
        m.Ramp( { s_center - rw2 / 2, d2.y1, s_center + rw2 / 2, d2.y1 + s_run }, 2, s_floor1, s_floor2 );
        m.Ramp( { d2.x0 - s_run, s_center - rw2 / 2, d2.x0, s_center + rw2 / 2 }, 3, s_floor1, s_floor2 );
        m.secondFloor = true;
        return m;
    }

    std::string Format( std::vector< Surface > const & surfaces )
    {
        std::string out;
        char buf[64];
        for ( auto const & s: surfaces )
        {
            if ( !out.empty() )
            {
                out += ";";
            }
            for ( size_t i = 0; i < s.size(); ++i )
            {
                std::snprintf( buf, sizeof( buf ), "%s%d,%d,%g", i ? "/" : "", s[i].x, s[i].y, s[i].z );
                out += buf;
            }
        }
        return out;
    }
}

std::string gArenaGen::Generate( unsigned int seed, std::string * summary )
{
    Random random( seed );

    // rules:
    // - the map is symmetric (four quarter turns, or a half turn), so it is fair and reads as designed
    // - two or three floors: the ground, the first floor at 3 and, in half the maps, a second one at 6;
    //   floors are 3 apart, so cycles (and their jumps) below never touch walls above
    // - every deck can be reached by a ramp; ramps climb 3 over 36 and have free ground in front
    // - structures keep 24 apart, and ramps keep off the lanes where the cycles spawn
    //   (decks may pass over them: cycles drive under decks)
    bool threeFloors = random.Chance( 50 );
    int turns = random.Chance( 65 ) ? 4 : 2;

    std::vector< Rect > lanes = SpawnLanes();

    // 1. the middle. Three floor maps with four-fold symmetry always get their second floor here:
    // the quarters are too small for a two floor building.
    int middleKind = threeFloors && turns == 4 ? 0 : random.Range( 0, 3 ); // 0: building, 1: valley, 2: plateau, 3: open
    Module middle;
    if ( middleKind == 0 )
    {
        if ( threeFloors )
        {
            middle = random.Chance( 50 ) ? Interchange( random ) : Tower( random );
        }
        else
        {
            middle = CenteredOverpass( random, s_center, s_center, random.Chance( 50 ), random.Range( 60, 100 ), random.Range( 18, 24 ), 1 );
        }
    }
    else if ( middleKind == 1 )
    {
        int size = random.Range( 100, 140 );
        middle = Bowl( s_center - size / 2, s_center - size / 2, size, 32, 3 );
    }
    else if ( middleKind == 2 )
    {
        int half = random.Range( 30, 45 );
        middle = Plateau( random, { s_center - half, s_center - half, s_center + half, s_center + half }, false );
    }

    // 2. structures in one part of the map, later copied to the others by turning
    int partX0 = s_margin, partY0 = s_margin;
    int partX1 = turns == 4 ? s_center - s_gap / 2 : 2 * s_center - s_margin;
    int partY1 = s_center - s_gap / 2;
    int wanted = turns == 4 ? random.Range( 1, 2 ) : random.Range( 2, 3 );
    bool haveSecond = middle.secondFloor;
    std::vector< Module > placed;

    for ( int n = 0; n < wanted; ++n )
    {
        for ( int attempt = 0; attempt < 120; ++attempt )
        {
            Module m;
            int kind = random.Range( 0, 99 );
            bool needSecond = threeFloors && !haveSecond;
            if ( needSecond || ( threeFloors && kind < 25 ) )
            {
                int w = random.Range( 80, 100 ), h = random.Range( 50, 64 );
                if ( random.Chance( 50 ) ) std::swap( w, h );
                int x0 = random.Range( partX0, partX1 - w );
                int y0 = random.Range( partY0, partY1 - h );
                m = Plateau( random, { x0, y0, x0 + w, y0 + h }, true );
            }
            else if ( kind < 55 )
            {
                int w = random.Range( 44, 80 ), h = random.Range( 36, 64 );
                int x0 = random.Range( partX0, partX1 - w );
                int y0 = random.Range( partY0, partY1 - h );
                m = Plateau( random, { x0, y0, x0 + w, y0 + h }, false );
            }
            else if ( kind < 85 )
            {
                bool alongX = random.Chance( 50 );
                int span = random.Range( 40, 90 ), width = random.Range( 16, 22 );
                int cx = random.Range( partX0, partX1 ), cy = random.Range( partY0, partY1 );
                m = CenteredOverpass( random, cx, cy, alongX, span, width, 1 );
            }
            else
            {
                int size = random.Range( 80, 110 );
                int x0 = random.Range( partX0, partX1 - size );
                int y0 = random.Range( partY0, partY1 - size );
                m = Bowl( x0, y0, size, 32, 3 );
            }

            // does it fit? Inside its part, ramps off the spawn lanes, apart from everything else
            bool fits = true;
            auto inside = [&]( Rect const & r )
            {
                return r.x0 >= partX0 && r.y0 >= partY0 && r.x1 <= partX1 && r.y1 <= partY1;
            };
            auto clear = [&]( Rect const & r )
            {
                for ( auto const * other: { &middle } )
                {
                    for ( auto const & o: other->footprint ) if ( r.Overlaps( o, s_gap ) ) return false;
                    for ( auto const & o: other->overhead )  if ( r.Overlaps( o, s_gap ) ) return false;
                }
                for ( auto const & other: placed )
                {
                    for ( auto const & o: other.footprint ) if ( r.Overlaps( o, s_gap ) ) return false;
                    for ( auto const & o: other.overhead )  if ( r.Overlaps( o, s_gap ) ) return false;
                }
                return true;
            };
            for ( auto const & r: m.footprint )
            {
                fits = fits && inside( r ) && clear( r );
                for ( auto const & lane: lanes )
                {
                    fits = fits && !r.Overlaps( lane, 0 );
                }
            }
            for ( auto const & r: m.overhead )
            {
                fits = fits && inside( r ) && clear( r );
            }
            if ( fits )
            {
                haveSecond = haveSecond || m.secondFloor;
                placed.push_back( m );
                break;
            }
        }
    }

    // 3. all surfaces: the middle once, the rest turned into every part of the map
    std::vector< Surface > all = middle.surfaces;
    int step = turns == 4 ? 1 : 2;
    for ( int quarter = 0; quarter < 4; quarter += step )
    {
        for ( auto const & m: placed )
        {
            for ( auto const & s: m.surfaces )
            {
                Surface turned;
                for ( auto const & c: s )
                {
                    turned.push_back( Rotate( c, quarter ) );
                }
                all.push_back( turned );
            }
        }
    }

    if ( summary )
    {
        static char const * const middleNames[] = { "building", "valley", "plateau", "open" };
        char buf[160];
        std::snprintf( buf, sizeof( buf ), "%d floors, %s symmetry, middle: %s, %d structures per part, %d surfaces",
                       haveSecond ? 3 : 2, turns == 4 ? "4-fold" : "2-fold", middleNames[ middleKind ],
                       static_cast< int >( placed.size() ), static_cast< int >( all.size() ) );
        *summary = buf;
    }
    return Format( all );
}
