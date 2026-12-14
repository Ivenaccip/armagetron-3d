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
#include <cstdlib>
#include <initializer_list>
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
    const int s_walkLeg = 36;     // shortest straight stretch of a walkway before or after a corner
    const int s_walkLegShort = 24; // the same, where nothing else fits
    const int s_walkPad = 6;      // how far the landing at a walkway corner sticks out to each side
    const int s_walkBend = 80;    // a corner counts like this much extra length: straight routes come first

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

    //! corners of a surface; trap surfaces also have a timing (period, open, phase in seconds)
    struct Surface: public std::vector< Corner >
    {
        Surface() {}
        Surface( std::initializer_list< Corner > corners ): std::vector< Corner >( corners ) {}
        int period = 0, open = 0, phase = 0;
        // special pieces of track (eTerrainZone): 'b' boost (a: period, b: on, c: phase),
        // 'l' launch pad (a: distance from its middle to where cycles land, b: landing height),
        // 'i' pad that turns gravity around (a: seconds); dx, dy: the direction they work in
        char zone = 0;
        int dx = 0, dy = 0;
        double a = 0, b = 0, c = 0;
    };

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
        std::vector< Rect > low;        //!< ground it covers that bridges may pass over (valleys)
        std::vector< Rect > floor1;     //!< decks on the first floor, where walkways can connect
        bool secondFloor = false;
        int laneWidth = 0;              //!< if set, walkways reach floor1 only in the middle of a side, this wide
        int directSurface[4] = { -1, -1, -1, -1 }; //!< per side: ramp from the ground in that lane (taken out where a walkway arrives)
        std::vector< Rect > directFoot; //!< the ground those ramps cover (part of footprint)

        void Add( Module const & o )
        {
            surfaces.insert( surfaces.end(), o.surfaces.begin(), o.surfaces.end() );
            footprint.insert( footprint.end(), o.footprint.begin(), o.footprint.end() );
            overhead.insert( overhead.end(), o.overhead.begin(), o.overhead.end() );
            low.insert( low.end(), o.low.begin(), o.low.end() );
            floor1.insert( floor1.end(), o.floor1.begin(), o.floor1.end() );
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

    Rect RotateRect( Rect const & r, int quarter )
    {
        Corner a = Rotate( { r.x0, r.y0, 0 }, quarter ), b = Rotate( { r.x1, r.y1, 0 }, quarter );
        return { std::min( a.x, b.x ), std::min( a.y, b.y ), std::max( a.x, b.x ), std::max( a.y, b.y ) };
    }

    // ---- structures ----

    // a deck on the first floor with one or two ramps from the ground; sometimes with a
    // second floor on top, reached by a ramp that runs on the first floor
    Module Plateau( Random & random, Rect const & d, bool secondFloor )
    {
        Module m;
        m.Deck( d, s_floor1 );
        m.overhead.push_back( d );
        m.floor1.push_back( d );

        int w = d.x1 - d.x0, h = d.y1 - d.y0;
        bool alongX = w >= h;
        int length = alongX ? w : h, across = alongX ? h : w;

        // the second floor sits at one end of the first one
        int topEnd = -1; // side of the first floor the second floor is on
        // in front of the ramp up to it, at least s_walkLeg of straight first floor
        int a = std::min( random.Range( 22, 30 ), length - s_run - 6 - s_walkLeg );
        if ( secondFloor && a >= 20 && across >= 34 )
        {
            int b = std::min( random.Range( 26, 32 ), across - 10 ), rw = std::min( random.Range( 18, 22 ), b - 4 );
            rw -= rw % 2;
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
                m.floor1.push_back( { deck.x0, deck.y0, mid - s_jumpGap / 2, deck.y1 } );
                m.floor1.push_back( { mid + s_jumpGap / 2, deck.y0, deck.x1, deck.y1 } );
            }
            else
            {
                int mid = ( deck.y0 + deck.y1 ) / 2;
                m.Deck( { deck.x0, deck.y0, deck.x1, mid - s_jumpGap / 2 }, z );
                m.Deck( { deck.x0, mid + s_jumpGap / 2, deck.x1, deck.y1 }, z );
                m.floor1.push_back( { deck.x0, deck.y0, deck.x1, mid - s_jumpGap / 2 } );
                m.floor1.push_back( { deck.x0, mid + s_jumpGap / 2, deck.x1, deck.y1 } );
            }
        }
        else
        {
            m.Deck( deck, z );
        }
        m.overhead.push_back( deck );
        if ( floorLevel == 1 && !gap )
        {
            m.floor1.push_back( deck );
        }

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
        span -= span % 2;     // even sizes, so it is exactly centered and turns onto itself
        width -= width % 2;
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
        m.low.push_back( { x0, y0, x1, y1 } );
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

    // a crossroads on the first floor: a square with four arms, each with a ramp from the ground
    Module Crossroads( Random & random )
    {
        Module m;
        int h = random.Range( 9, 12 ), arm = random.Range( 26, 44 );
        Rect c = { s_center - h, s_center - h, s_center + h, s_center + h };
        Rect arms[4] = { { c.x0, c.y0 - arm, c.x1, c.y0 }, { c.x1, c.y0, c.x1 + arm, c.y1 },
                         { c.x0, c.y1, c.x1, c.y1 + arm }, { c.x0 - arm, c.y0, c.x0, c.y1 } };
        m.Deck( c, s_floor1 );
        m.overhead.push_back( c );
        m.floor1.push_back( c );
        for ( int side = 0; side < 4; ++side )
        {
            m.Deck( arms[side], s_floor1 );
            m.overhead.push_back( arms[side] );
            m.floor1.push_back( arms[side] );
            m.GroundRamp( arms[side], side, s_center, 2 * h, s_floor1 );
        }
        return m;
    }

    // a two floor tower. Its second floor is reached by four ramps that start right at the
    // edge of the first floor, in the middle of each side. Walkways arrive there in line
    // with them; where no walkway arrives, a ramp from the ground continues straight up.
    // Either way the second floor is reached without turning on the tower. The first
    // floor has ramps of its own near the corners, turning around the tower.
    Module Tower( Random & random )
    {
        Module m;
        int half2 = random.Range( 18, 22 ), rw2 = random.Range( 20, 24 ), rw = random.Range( 16, 20 );
        rw2 -= rw2 % 2;
        int half1 = half2 + s_run;
        Rect d1 = { s_center - half1, s_center - half1, s_center + half1, s_center + half1 };
        Rect d2 = { s_center - half2, s_center - half2, s_center + half2, s_center + half2 };
        m.Deck( d1, s_floor1 );
        m.Deck( d2, s_floor2 );
        m.overhead.push_back( d1 );
        m.floor1.push_back( d1 );
        int h = rw2 / 2;
        m.Ramp( { s_center - h, d1.y0, s_center + h, d2.y0 }, 0, s_floor1, s_floor2 );
        m.Ramp( { d2.x1, s_center - h, d1.x1, s_center + h }, 1, s_floor1, s_floor2 );
        m.Ramp( { s_center - h, d2.y1, s_center + h, d1.y1 }, 2, s_floor1, s_floor2 );
        m.Ramp( { d1.x0, s_center - h, d2.x0, s_center + h }, 3, s_floor1, s_floor2 );
        for ( int side = 0; side < 4; ++side )
        {
            m.GroundRamp( d1, side, s_center, rw2, s_floor1 );
            m.directSurface[ side ] = static_cast< int >( m.surfaces.size() ) - 1;
            m.directFoot.push_back( m.footprint[ m.footprint.size() - 2 ] );
            m.directFoot.push_back( m.footprint[ m.footprint.size() - 1 ] );
        }
        // the first floor's own ramps, one per side near a corner, all turning the same way
        int nearCorner = 6 + rw / 2;
        m.GroundRamp( d1, 0, d1.x0 + nearCorner, rw, s_floor1 );
        m.GroundRamp( d1, 1, d1.y0 + nearCorner, rw, s_floor1 );
        m.GroundRamp( d1, 2, d1.x1 - nearCorner, rw, s_floor1 );
        m.GroundRamp( d1, 3, d1.y1 - nearCorner, rw, s_floor1 );
        m.secondFloor = true;
        m.laneWidth = rw2;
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
            if ( s.period > 0 )
            {
                std::snprintf( buf, sizeof( buf ), "!%d,%d,%d/", s.period, s.open, s.phase );
                out += buf;
            }
            switch ( s.zone )
            {
            case 'b':
                std::snprintf( buf, sizeof( buf ), "@b,%g,%g,%g,%d,%d/", s.a, s.b, s.c, s.dx, s.dy );
                out += buf;
                break;
            case 'l':
                std::snprintf( buf, sizeof( buf ), "@l,%d,%d,%g,%g/", s.dx, s.dy, s.a, s.b );
                out += buf;
                break;
            case 'i':
                std::snprintf( buf, sizeof( buf ), "@i,%g,%d,%d/", s.a, s.dx, s.dy );
                out += buf;
                break;
            default:
                break;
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

// one try at an arena; unlinked counts the structures no walkway reaches
static std::string sg_GenerateOnce( unsigned int seed, std::string * summary, int & unlinked, bool withPieces )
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
        // with four-fold symmetry the middle must look the same from every side, so the
        // walkways of all four parts meet it the same way
        if ( threeFloors )
        {
            // the tower in one of three four-fold maps (otherwise the crossroads, and the
            // second floor goes on a plateau in each part); in half the two-fold ones
            if ( turns == 4 )
            {
                middle = random.Chance( 33 ) ? Tower( random ) : Crossroads( random );
            }
            else
            {
                middle = random.Chance( 50 ) ? Interchange( random ) : Tower( random );
            }
        }
        else if ( turns == 4 )
        {
            middle = Crossroads( random );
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

    // a middle without a first floor gets a hub deck for the walkways to meet on (placed
    // now, so structures keep away from it; taken out again if no walkway reaches it)
    size_t withoutHub = middle.surfaces.size();
    bool hub = middle.floor1.empty();
    if ( hub )
    {
        int half = random.Range( 18, 24 );
        Rect deck = { s_center - half, s_center - half, s_center + half, s_center + half };
        middle.Deck( deck, s_floor1 );
        middle.overhead.push_back( deck );
        middle.floor1.push_back( deck );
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
                int w = random.Range( 108, 124 ), h = random.Range( 50, 60 );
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
                    for ( auto const & o: other->low )       if ( r.Overlaps( o, s_gap ) ) return false;
                }
                for ( auto const & other: placed )
                {
                    for ( auto const & o: other.footprint ) if ( r.Overlaps( o, s_gap ) ) return false;
                    for ( auto const & o: other.overhead )  if ( r.Overlaps( o, s_gap ) ) return false;
                    for ( auto const & o: other.low )       if ( r.Overlaps( o, s_gap ) ) return false;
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
            for ( auto const & r: m.low )
            {
                fits = fits && inside( r ) && clear( r );
                for ( auto const & lane: lanes )
                {
                    fits = fits && !r.Overlaps( lane, 0 );
                }
            }
            if ( fits )
            {
                haveSecond = haveSecond || m.secondFloor;
                placed.push_back( m );
                break;
            }
        }
    }

    // 3. walkways on the first floor, so the floors form one network: every structure
    // with a first floor deck gets a bridge to the first floor in the middle (a small
    // hub deck is added there if the middle has none)

    // everything turned into the other parts of the map, so walkways (which may reach past
    // our part to meet the middle) can be checked against what is there
    int step = turns == 4 ? 1 : 2;
    auto turnedCopies = [&]( std::vector< Rect > const & list )
    {
        std::vector< Rect > out;
        for ( int quarter = step; quarter < 4; quarter += step )
        {
            for ( auto const & r: list )
            {
                out.push_back( RotateRect( r, quarter ) );
            }
        }
        return out;
    };
    // the other parts' structures: their ramps, and their decks on the first floor (a
    // walkway can pass under a second floor deck, as cycles do on the ground under the first)
    std::vector< Rect > otherRamps, otherDecks;
    for ( auto const & m: placed )
    {
        auto ramps = turnedCopies( m.footprint ), decks = turnedCopies( m.floor1 );
        otherRamps.insert( otherRamps.end(), ramps.begin(), ramps.end() );
        otherDecks.insert( otherDecks.end(), decks.begin(), decks.end() );
    }

    // first try to reach the middle; a structure that can't gets a walkway to one that did
    // (in any part of the map). Only middle decks that turn onto middle decks count, so
    // the walkways of the other parts meet the middle too.
    auto same = []( Rect const & a, Rect const & b )
    {
        return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1;
    };
    std::vector< Rect > middleTargets;
    for ( auto const & t: middle.floor1 )
    {
        bool turnsOntoDeck = true;
        for ( auto const & r: turnedCopies( { t } ) )
        {
            bool found = false;
            for ( auto const & o: middle.floor1 )
            {
                found = found || same( o, r );
            }
            turnsOntoDeck = turnsOntoDeck && found;
        }
        if ( turnsOntoDeck )
        {
            middleTargets.push_back( t );
        }
    }
    std::vector< Rect > walks;   // walkway pieces in our part of the map
    std::vector< Rect > reached = middleTargets;
    std::vector< bool > linked( placed.size(), false );
    for ( int pass = 0; pass < 2; ++pass )
    for ( size_t i = 0; i < placed.size(); ++i )
    {
        Module const & m = placed[i];
        if ( linked[i] || m.floor1.empty() || middleTargets.empty() )
        {
            continue;
        }
        Rect const d = m.floor1.front();
        int w = random.Range( 20, 24 );
        w -= w % 2;
        std::vector< Rect > const targets = pass == 0 ? middleTargets : reached;
        int freeWidth = w;

        // a route is free if its pieces are real, stay inside the rim, do not cross ramps,
        // keep apart from other decks on the first floor (touching its own two decks is
        // fine), and keep off their own copies in the other parts of the map
        auto routeFree = [&]( std::vector< Rect > const & route, Rect const & target )
        {
            // the ramps from the ground in the lanes this walkway (and its copies) arrive in
            // give way to it
            std::vector< Rect > lastPieces = turnedCopies( { route.back() } );
            lastPieces.push_back( route.back() );
            auto givesWay = [&]( Rect const & o )
            {
                bool direct = false;
                for ( auto const & f: middle.directFoot ) direct = direct || same( f, o );
                if ( !direct ) return false;
                for ( auto const & l: lastPieces )
                {
                    if ( ( o.x0 == l.x0 && o.x1 == l.x1 ) || ( o.y0 == l.y0 && o.y1 == l.y1 ) ) return true;
                }
                return false;
            };
            std::vector< Rect > middleRamps;
            for ( auto const & o: middle.footprint )
            {
                if ( !givesWay( o ) ) middleRamps.push_back( o );
            }
            auto blocked = [&]( Rect const & r, std::vector< Rect > const & list, int gap )
            {
                for ( auto const & o: list )
                {
                    if ( !same( o, d ) && !same( o, target ) && r.Overlaps( o, gap ) )
                    {
                        return true;
                    }
                }
                return false;
            };
            auto turnedRoute = turnedCopies( route );
            for ( auto const & r: route )
            {
                if ( r.x1 - r.x0 < 4 || r.y1 - r.y0 < 4 || r.x0 < s_margin || r.y0 < s_margin ||
                     r.x1 > 2 * s_center - s_margin || r.y1 > 2 * s_center - s_margin )
                {
                    return false;
                }
                for ( auto const & other: placed )
                {
                    if ( blocked( r, other.footprint, 0 ) || blocked( r, other.floor1, 6 ) ) return false;
                }
                if ( blocked( r, middleRamps, 0 ) || blocked( r, middle.floor1, 6 ) ||
                     blocked( r, otherRamps, 0 ) || blocked( r, otherDecks, 6 ) || blocked( r, walks, 6 ) )
                {
                    return false;
                }
                auto turnedWalks = turnedCopies( walks );
                for ( auto const & o: turnedWalks ) if ( r.Overlaps( o, 4 ) ) return false;
                for ( auto const & o: turnedRoute ) if ( r.Overlaps( o, 4 ) ) return false;
            }
            // the copies in the other parts must not run into the middle either
            for ( auto const & r: turnedRoute )
            {
                for ( auto const & o: middleRamps ) if ( r.Overlaps( o, 0 ) ) return false;
                for ( auto const & o: middle.floor1 )    if ( r.Overlaps( o, 0 ) ) return false;
            }
            return true;
        };

        // candidate routes into the target deck, through each of its sides at every point
        // along it: straight when the decks face each other, else with one corner, leaving
        // our deck at any point of its sides. Worked out for the bottom side; the other
        // sides are the same after turning or mirroring the map.
        auto candidates = [&]( Rect const & target, int minLeg )
        {
            auto mirror = []( Rect const & r ) { return Rect{ r.x0, -r.y1, r.x1, -r.y0 }; };
            auto swap = []( Rect const & r ) { return Rect{ r.y0, r.x0, r.y1, r.x1 }; };
            auto there = [&]( Rect const & r, int side )
            {
                return side == 0 ? r : side == 1 ? mirror( r ) : side == 2 ? swap( r ) : mirror( swap( r ) );
            };
            auto back = [&]( Rect const & r, int side )
            {
                return side == 0 ? r : side == 1 ? mirror( r ) : side == 2 ? swap( r ) : swap( mirror( r ) );
            };

            std::vector< std::pair< int, std::vector< Rect > > > out;   // (length, route)
            // walkways to the tower come in along the middle of a side, as wide as its ramps
            bool lane = middle.laneWidth > 0 && !middle.floor1.empty() && same( target, middle.floor1.front() );
            w = lane ? middle.laneWidth : freeWidth;
            int lo = w / 2, hi = w - w / 2;
            for ( int side = 0; side < 4; ++side )
            {
                Rect a = there( d, side ), t = there( target, side );
                if ( a.y1 > t.y0 - 4 )
                {
                    continue;   // our deck is not below this side
                }
                int txFrom = t.x0 + lo + 1, txTo = t.x1 - hi - 1;
                if ( lane )
                {
                    txFrom = txTo = s_center;   // in line with the tower's ramp (the middle of every side)
                }
                for ( int tx = txFrom; tx <= txTo; tx += 4 )
                {
                    std::vector< Rect > route;
                    if ( tx >= a.x0 && tx <= a.x1 )
                    {
                        route.push_back( back( Rect{ tx - lo, a.y1, tx + hi, t.y0 }, side ) );
                        out.push_back( { t.y0 - a.y1, route } );
                        continue;
                    }
                    // with a corner: a long enough straight stretch on both sides of it, and
                    // a landing at the corner, wider than the walkway, to turn on
                    int p = s_walkPad;
                    for ( int yy = a.y0 + lo; yy + hi <= a.y1; yy += 6 )
                    {
                        route.clear();
                        Rect pad = { tx - lo - p, yy - lo - p, tx + hi + p, yy + hi + p };
                        Rect leg;
                        if ( tx - lo - p - a.x1 >= minLeg )
                        {
                            leg = { a.x1, yy - lo, pad.x0, yy + hi };
                        }
                        else if ( a.x0 - ( tx + hi + p ) >= minLeg )
                        {
                            leg = { pad.x1, yy - lo, a.x0, yy + hi };
                        }
                        else
                        {
                            continue;
                        }
                        if ( t.y0 - pad.y1 < minLeg )
                        {
                            break;   // further up only gets shorter
                        }
                        route.push_back( leg );
                        route.push_back( pad );
                        route.push_back( { tx - lo, pad.y1, tx + hi, t.y0 } );
                        int length = std::abs( tx - ( a.x0 + a.x1 ) / 2 ) + t.y0 - yy + s_walkBend;
                        for ( auto & r: route )
                        {
                            r = back( r, side );
                        }
                        out.push_back( { length, route } );
                    }
                }
            }
            std::stable_sort( out.begin(), out.end(), []( std::pair< int, std::vector< Rect > > const & x, std::pair< int, std::vector< Rect > > const & y )
            {
                return x.first < y.first;
            } );
            return out;
        };

        // long straight stretches first; if nothing fits, a narrower walkway with
        // shorter ones (still with a landing at the corner)
        bool done = false;
        for ( int relaxed = 0; relaxed < 2 && !done; ++relaxed )
        {
            if ( relaxed )
            {
                freeWidth = std::min( freeWidth, 16 );
            }
            int minLeg = relaxed ? s_walkLegShort : s_walkLeg;
            for ( auto const & t: targets )
            {
                for ( auto const & candidate: candidates( t, minLeg ) )
                {
                    if ( routeFree( candidate.second, t ) )
                    {
                        walks.insert( walks.end(), candidate.second.begin(), candidate.second.end() );
                        done = true;
                        break;
                    }
                }
                if ( done )
                {
                    break;
                }
            }
        }
        if ( done )
        {
            linked[i] = true;
            reached.push_back( d );
            for ( auto const & r: turnedCopies( { d } ) )
            {
                reached.push_back( r );
            }
        }
    }

    // the tower: where a walkway (or a copy of it) arrives, the ramp from the ground in
    // that lane goes away; the walkway continues straight onto the ramp up to the second floor
    if ( middle.laneWidth > 0 )
    {
        std::vector< Rect > all = walks, turned = turnedCopies( walks );
        all.insert( all.end(), turned.begin(), turned.end() );
        std::vector< int > drop;
        for ( int side = 0; side < 4; ++side )
        {
            Rect const & ramp = middle.directFoot[ 2 * side ];
            bool fed = false;
            for ( auto const & piece: all ) fed = fed || piece.Overlaps( ramp, 0 );
            if ( fed )
            {
                drop.push_back( middle.directSurface[ side ] );
                Rect const foot[2] = { middle.directFoot[ 2 * side ], middle.directFoot[ 2 * side + 1 ] };
                for ( auto const & f: foot )
                {
                    for ( size_t k = 0; k < middle.footprint.size(); ++k )
                    {
                        if ( same( middle.footprint[k], f ) ) { middle.footprint.erase( middle.footprint.begin() + k ); break; }
                    }
                }
            }
        }
        std::sort( drop.rbegin(), drop.rend() );
        for ( int k: drop )
        {
            middle.surfaces.erase( middle.surfaces.begin() + k );
        }
    }

    unlinked = 0;
    for ( size_t i = 0; i < placed.size(); ++i )
    {
        unlinked += !linked[i] && !placed[i].floor1.empty() ? 1 : 0;
    }
    if ( hub && walks.empty() )
    {
        // nothing reaches the hub: no floating island in the middle
        middle.surfaces.resize( withoutHub );
        middle.overhead.clear();
        middle.floor1.clear();
    }

    // 4. traps, wherever they fit: holes in the ground that open into the void from time
    // to time, or a piece of walkway that drops away. They blink before they open.
    Module traps;
    int trapWalk = -1;   // index of the walkway piece with a trap in its middle
    // they first open 7 seconds or more into the round, then every period seconds
    int trapPeriod = random.Range( 18, 28 );
    int trapPhase = random.Range( 12, trapPeriod );
    {
        int longest = -1, longestLength = 0;
        for ( size_t i = 0; i < walks.size(); ++i )
        {
            int length = std::max( walks[i].x1 - walks[i].x0, walks[i].y1 - walks[i].y0 );
            if ( length > longestLength )
            {
                longest = static_cast< int >( i );
                longestLength = length;
            }
        }
        if ( longest >= 0 && longestLength >= 46 && random.Chance( 40 ) )
        {
            trapWalk = longest;
        }
        else
        {
            int holes = random.Range( 1, 2 );
            for ( int n = 0; n < holes; ++n )
            {
                for ( int attempt = 0; attempt < 150; ++attempt )
                {
                    int size = random.Range( 20, 28 );
                    int x0 = random.Range( partX0, partX1 - size );
                    int y0 = random.Range( partY0, partY1 - size );
                    Rect hole = { x0, y0, x0 + size, y0 + size };
                    bool ok = true;
                    auto avoid = [&]( std::vector< Rect > const & list, int gap )
                    {
                        for ( auto const & o: list ) ok = ok && !hole.Overlaps( o, gap );
                    };
                    for ( auto const & m: placed )
                    {
                        avoid( m.footprint, 10 ); avoid( m.overhead, 10 ); avoid( m.low, 10 );
                    }
                    avoid( middle.footprint, 10 ); avoid( middle.overhead, 10 ); avoid( middle.low, 10 );
                    // the copies of the hole in the other parts must miss the middle too
                    avoid( turnedCopies( middle.footprint ), 10 ); avoid( turnedCopies( middle.overhead ), 10 );
                    avoid( walks, 10 );
                    avoid( turnedCopies( walks ), 10 );
                    avoid( lanes, 6 );     // the lanes already keep 18 to each side of the spawn paths
                    avoid( traps.footprint, 30 );
                    if ( ok )
                    {
                        Surface s = { { hole.x0, hole.y0, 0 }, { hole.x1, hole.y0, 0 }, { hole.x1, hole.y1, 0 }, { hole.x0, hole.y1, 0 } };
                        s.period = trapPeriod;
                        s.open = 4;
                        s.phase = trapPhase;
                        traps.surfaces.push_back( s );
                        traps.footprint.push_back( hole );
                        break;
                    }
                }
            }
        }
    }

    // walkway surfaces; the trap piece splits its walkway in three
    Module walkways;
    for ( size_t i = 0; i < walks.size(); ++i )
    {
        Rect const & r = walks[i];
        if ( static_cast< int >( i ) != trapWalk )
        {
            walkways.Deck( r, s_floor1 );
            continue;
        }
        bool alongX = r.x1 - r.x0 >= r.y1 - r.y0;
        int mid = alongX ? ( r.x0 + r.x1 ) / 2 : ( r.y0 + r.y1 ) / 2;
        int half = 8;
        Rect a = alongX ? Rect{ r.x0, r.y0, mid - half, r.y1 } : Rect{ r.x0, r.y0, r.x1, mid - half };
        Rect t = alongX ? Rect{ mid - half, r.y0, mid + half, r.y1 } : Rect{ r.x0, mid - half, r.x1, mid + half };
        Rect b = alongX ? Rect{ mid + half, r.y0, r.x1, r.y1 } : Rect{ r.x0, mid + half, r.x1, r.y1 };
        walkways.Deck( a, s_floor1 );
        walkways.Deck( t, s_floor1 );
        walkways.surfaces.back().period = trapPeriod;
        walkways.surfaces.back().open = 5;
        walkways.surfaces.back().phase = trapPhase;
        walkways.Deck( b, s_floor1 );
    }
    placed.push_back( walkways );
    placed.push_back( traps );
    bool haveTraps = !traps.surfaces.empty() || trapWalk >= 0;

    // 5. all surfaces: the middle once, the rest turned into every part of the map
    std::vector< Surface > all = middle.surfaces;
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
                turned.period = s.period;
                turned.open = s.open;
                turned.phase = s.phase;
                all.push_back( turned );
            }
        }
    }

    // 6. special pieces of track, one of each kind per part where they fit. They get their own
    // random numbers, so the rest of the arena is the same with or without them.
    int boosts = 0, launches = 0, inverts = 0;
    if ( withPieces )
    {
        std::vector< Surface > pieces;
        Random pr( seed * 2246822519u + 3266489917u );

        // every surface as a box: where it lies and how high
        struct Box { Rect r; double z0, z1; bool trap; Surface const * s; };
        std::vector< Box > boxes;
        for ( auto const & sf: all )
        {
            Box b = { { 1 << 20, 1 << 20, -( 1 << 20 ), -( 1 << 20 ) }, 1E+9, -1E+9, sf.period > 0, &sf };
            for ( auto const & c: sf )
            {
                b.r.x0 = std::min( b.r.x0, c.x ); b.r.y0 = std::min( b.r.y0, c.y );
                b.r.x1 = std::max( b.r.x1, c.x ); b.r.y1 = std::max( b.r.y1, c.y );
                b.z0 = std::min( b.z0, c.z ); b.z1 = std::max( b.z1, c.z );
            }
            boxes.push_back( b );
        }
        // height of a box's surface at a point inside it (they are rectangles: bilinear is exact)
        auto heightAt = [&]( Box const & b, double x, double y ) -> double
        {
            double u = b.r.x1 > b.r.x0 ? ( x - b.r.x0 ) / ( b.r.x1 - b.r.x0 ) : 0;
            double v = b.r.y1 > b.r.y0 ? ( y - b.r.y0 ) / ( b.r.y1 - b.r.y0 ) : 0;
            double z00 = b.z0, z10 = b.z0, z11 = b.z0, z01 = b.z0;
            for ( auto const & c: *b.s )
            {
                bool right = c.x == b.r.x1, upper = c.y == b.r.y1;
                ( right ? ( upper ? z11 : z10 ) : ( upper ? z01 : z00 ) ) = c.z;
            }
            return ( z00 * ( 1 - u ) + z10 * u ) * ( 1 - v ) + ( z01 * ( 1 - u ) + z11 * u ) * v;
        };
        auto inside = []( Rect const & r, double x, double y )
        {
            return x > r.x0 && x < r.x1 && y > r.y0 && y < r.y1;
        };

        std::vector< Rect > taken;  // pieces placed so far, with their copies in the other parts
        auto copies = [&]( Rect const & r )
        {
            std::vector< Rect > out = { r };
            for ( int quarter = step; quarter < 4; quarter += step )
            {
                out.push_back( RotateRect( r, quarter ) );
            }
            return out;
        };
        // r and its copies keep apart from each other and from the pieces so far
        auto apart = [&]( Rect const & r, int gap )
        {
            auto list = copies( r );
            for ( size_t i = 0; i < list.size(); ++i )
            {
                for ( size_t j = i + 1; j < list.size(); ++j )
                {
                    if ( list[i].Overlaps( list[j], gap ) ) return false;
                }
                for ( auto const & t: taken )
                {
                    if ( list[i].Overlaps( t, gap ) ) return false;
                }
            }
            return true;
        };
        // nothing lower than height 'below' near r, and off the spawn lanes
        auto clear = [&]( Rect const & r, int gap, double below )
        {
            for ( auto const & b: boxes )
            {
                if ( b.z0 < below && r.Overlaps( b.r, gap ) ) return false;
            }
            for ( auto const & l: lanes )
            {
                if ( r.Overlaps( l, 0 ) ) return false;
            }
            return true;
        };
        auto inPart = [&]( Rect const & r )
        {
            return r.x0 >= partX0 && r.y0 >= partY0 && r.x1 <= partX1 && r.y1 <= partY1;
        };
        auto piece = [&]( char zone, Rect const & r, double z, int dx, int dy, double a, double b, double c )
        {
            Surface sf = { { r.x0, r.y0, z }, { r.x1, r.y0, z }, { r.x1, r.y1, z }, { r.x0, r.y1, z } };
            sf.zone = zone; sf.dx = dx; sf.dy = dy; sf.a = a; sf.b = b; sf.c = c;
            pieces.push_back( sf );
            auto list = copies( r );
            taken.insert( taken.end(), list.begin(), list.end() );
        };
        auto toMiddle = [&]( Rect const & r, bool alongX, int & dx, int & dy )
        {
            // point to whichever end of r is nearer the middle of the map
            dx = dy = 0;
            if ( alongX )
            {
                dx = std::abs( r.x0 - s_center ) < std::abs( r.x1 - s_center ) ? -1 : 1;
            }
            else
            {
                dy = std::abs( r.y0 - s_center ) < std::abs( r.y1 - s_center ) ? -1 : 1;
            }
        };

        // a. boost: a strip in the middle of the longest straight walkway piece, pointing
        // to the middle of the map; on open ground if no walkway is long enough
        {
            int bestWalk = -1, bestLength = 0;
            for ( size_t i = 0; i < walks.size(); ++i )
            {
                Rect const & r = walks[i];
                int length = std::max( r.x1 - r.x0, r.y1 - r.y0 );
                if ( static_cast< int >( i ) != trapWalk && length >= 64 && length > bestLength )
                {
                    bestWalk = static_cast< int >( i );
                    bestLength = length;
                }
            }
            Rect strip = { 0, 0, 0, 0 };
            bool alongX = false, found = false;
            double z = 0;
            if ( bestWalk >= 0 )
            {
                Rect const & r = walks[ bestWalk ];
                alongX = r.x1 - r.x0 >= r.y1 - r.y0;
                int cx = ( r.x0 + r.x1 ) / 2, cy = ( r.y0 + r.y1 ) / 2;
                strip = alongX ? Rect{ cx - 17, r.y0 + 4, cx + 17, r.y1 - 4 } : Rect{ r.x0 + 4, cy - 17, r.x1 - 4, cy + 17 };
                z = s_floor1;
                found = apart( strip, 2 );
            }
            for ( int attempt = 0; !found && attempt < 300; ++attempt )
            {
                alongX = pr.Chance( 50 );
                int w = alongX ? 44 : 22, h = alongX ? 22 : 44;
                int x0 = pr.Range( partX0, partX1 - w ), y0 = pr.Range( partY0, partY1 - h );
                strip = { x0, y0, x0 + w, y0 + h };
                z = 0;
                found = clear( strip, 6, 1 ) && apart( strip, 20 );
            }
            if ( found )
            {
                int dx, dy;
                toMiddle( strip, alongX, dx, dy );
                piece( 'b', strip, z, dx, dy, 9, 6, pr.Range( 0, 8 ) );
                ++boosts;
            }
        }

        // b. launch pad on open ground, throwing cycles onto a deck ahead. The flight is
        // checked for a cycle at 15, 20 and 30 (world units per second, on the default
        // single player arena size) and across the whole width of the pad.
        {
            static const int dirs[4][2] = { { 0, 1 }, { 1, 0 }, { 0, -1 }, { -1, 0 } };
            double const scale = .35355, g = 20;
            // try spots in front of the decks, facing them
            std::vector< Box const * > decks;
            for ( auto const & b: boxes )
            {
                if ( !b.trap && b.z0 == b.z1 && b.z0 >= s_floor1 && b.r.x1 - b.r.x0 >= 30 && b.r.y1 - b.r.y0 >= 30 )
                {
                    decks.push_back( &b );
                }
            }
            for ( int attempt = 0; attempt < 1500 && launches == 0 && !decks.empty(); ++attempt )
            {
                Box const & d = *decks[ pr.Range( 0, static_cast< int >( decks.size() ) - 1 ) ];
                int k = pr.Range( 0, 3 );      // direction of the throw
                int dx = dirs[k][0], dy = dirs[k][1];
                int n = pr.Range( 26, 70 );    // from the middle of the pad to the edge of the deck
                int x0, y0;
                if ( dx != 0 )
                {
                    if ( d.r.y1 - d.r.y0 < 26 ) continue;
                    y0 = pr.Range( d.r.y0 + 3, d.r.y1 - 23 );
                    x0 = ( dx > 0 ? d.r.x0 - n : d.r.x1 + n ) - 10;
                }
                else
                {
                    if ( d.r.x1 - d.r.x0 < 26 ) continue;
                    x0 = pr.Range( d.r.x0 + 3, d.r.x1 - 23 );
                    y0 = ( dy > 0 ? d.r.y0 - n : d.r.y1 + n ) - 10;
                }
                Rect pad = { x0, y0, x0 + 20, y0 + 20 };
                if ( !inPart( pad ) )
                {
                    continue;
                }
                double mx = x0 + 10, my = y0 + 10;
                Rect approach = dx > 0 ? Rect{ x0 - 30, y0, x0, y0 + 20 } : dx < 0 ? Rect{ x0 + 20, y0, x0 + 50, y0 + 20 } :
                                dy > 0 ? Rect{ x0, y0 - 30, x0 + 20, y0 } : Rect{ x0, y0 + 20, x0 + 20, y0 + 50 };
                if ( !clear( pad, 4, 1E+9 ) || !clear( approach, 0, 1 ) || !apart( pad, 24 ) )
                {
                    continue;
                }

                // the first flat deck ahead that covers the width of the pad
                Box const * target = nullptr;
                double nearEdge = 1E+9, farEdge = 0;
                for ( auto const & b: boxes )
                {
                    if ( b.trap || b.z0 != b.z1 || b.z0 < s_floor1 )
                    {
                        continue;
                    }
                    double n, f;
                    bool covers;
                    if ( dx != 0 )
                    {
                        covers = b.r.y0 <= y0 - 2 && b.r.y1 >= y0 + 22;
                        n = dx > 0 ? b.r.x0 - mx : mx - b.r.x1;
                        f = dx > 0 ? b.r.x1 - mx : mx - b.r.x0;
                    }
                    else
                    {
                        covers = b.r.x0 <= x0 - 2 && b.r.x1 >= x0 + 22;
                        n = dy > 0 ? b.r.y0 - my : my - b.r.y1;
                        f = dy > 0 ? b.r.y1 - my : my - b.r.y0;
                    }
                    if ( covers && n >= 24 && n < nearEdge )
                    {
                        target = &b;
                        nearEdge = n;
                        farEdge = f;
                    }
                }
                double land = nearEdge + 16;
                if ( !target || nearEdge > 70 || land > farEdge - 14 )
                {
                    continue;
                }

                // fly it
                bool ok = true;
                double zt = target->z0;
                for ( double speed: { 15.0, 20.0, 30.0 } )
                {
                    for ( double side: { -8.0, 0.0, 8.0 } )
                    {
                        double total = 10 + land;   // from the edge the cycles drive in over
                        double tf = std::min( 2.5, std::max( .4, total * scale / speed ) );
                        double vz = zt / tf + .5 * g * tf;
                        if ( vz * vz / ( 2 * g ) > 12 )
                        {
                            ok = false;
                        }
                        double ex = mx - dx * 10 + ( dy != 0 ? side : 0 ), ey = my - dy * 10 + ( dx != 0 ? side : 0 );
                        bool landed = false;
                        for ( double t = .01; ok && !landed && t < 3; t += .01 )
                        {
                            double d = speed / scale * t;
                            double x = ex + dx * d, y = ey + dy * d, z = vz * t - .5 * g * t * t;
                            bool down = vz - g * t <= 0;
                            for ( auto const & b: boxes )
                            {
                                if ( b.z1 < 0 || !inside( b.r, x, y ) )
                                {
                                    continue;
                                }
                                double h = heightAt( b, x, y );
                                if ( h > z - .05 && h < z + 1.05 )
                                {
                                    // touches it: fine only coming down onto the target, well inside it
                                    double margin = std::min( std::min( x - b.r.x0, b.r.x1 - x ), std::min( y - b.r.y0, b.r.y1 - y ) );
                                    if ( &b == target && down && margin >= 10 )
                                    {
                                        landed = true;
                                    }
                                    else
                                    {
                                        ok = false;
                                    }
                                    break;
                                }
                            }
                            if ( down && z < 0 )
                            {
                                ok = false;
                            }
                        }
                        ok = ok && landed;
                    }
                }
                if ( ok )
                {
                    piece( 'l', pad, 0, dx, dy, land, zt, 0 );
                    ++launches;
                }
            }
        }

        // c. a pad on the ground under a deck of the first floor, near its edge: gravity turns
        // around and the cycles ride under the deck (and the walkways joined to it) for up to
        // 4 seconds. The stretch they ride straight on must not cross the stretches of the
        // copies in the other parts (under the middle they would meet head on).
        {
            std::vector< Box const * > decks;
            for ( auto const & b: boxes )
            {
                if ( !b.trap && b.z0 == b.z1 && b.z0 == s_floor1 && b.r.x1 - b.r.x0 >= 30 && b.r.y1 - b.r.y0 >= 30 )
                {
                    decks.push_back( &b );
                }
            }
            for ( int attempt = 0; attempt < 1200 && inverts == 0 && !decks.empty(); ++attempt )
            {
                Box const & d = *decks[ pr.Range( 0, static_cast< int >( decks.size() ) - 1 ) ];
                int side = pr.Range( 0, 3 );   // the edge the cycles come in under: 0 south, 1 east, 2 north, 3 west
                int const size = 18, in = 8;
                Rect pad, gapStrip, approach;
                if ( side == 0 || side == 2 )
                {
                    int x0 = pr.Range( d.r.x0 + 6, d.r.x1 - 6 - size );
                    int y0 = side == 0 ? d.r.y0 + in : d.r.y1 - in - size;
                    pad = { x0, y0, x0 + size, y0 + size };
                    gapStrip = side == 0 ? Rect{ x0, d.r.y0, x0 + size, y0 } : Rect{ x0, y0 + size, x0 + size, d.r.y1 };
                    approach = side == 0 ? Rect{ x0, d.r.y0 - 30, x0 + size, d.r.y0 } : Rect{ x0, d.r.y1, x0 + size, d.r.y1 + 30 };
                }
                else
                {
                    int y0 = pr.Range( d.r.y0 + 6, d.r.y1 - 6 - size );
                    int x0 = side == 3 ? d.r.x0 + in : d.r.x1 - in - size;
                    pad = { x0, y0, x0 + size, y0 + size };
                    gapStrip = side == 3 ? Rect{ d.r.x0, y0, x0, y0 + size } : Rect{ x0 + size, y0, d.r.x1, y0 + size };
                    approach = side == 3 ? Rect{ d.r.x0 - 30, y0, d.r.x0, y0 + size } : Rect{ d.r.x1, y0, d.r.x1 + 30, y0 + size };
                }
                // how far a cycle can ride straight on under the first floor from the pad (over
                // joined decks, walkways too); the cycles should get most of their seconds
                static const int inwardDir[4][2] = { { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 0 } };
                int ix = inwardDir[side][0], iy = inwardDir[side][1];
                auto covered = [&]( double x, double y )
                {
                    for ( auto const & b: boxes )
                    {
                        if ( !b.trap && b.z0 == b.z1 && b.z0 == s_floor1 && inside( b.r, x, y ) ) return true;
                    }
                    return false;
                };
                double run = 0;
                {
                    double sx = ( pad.x0 + pad.x1 ) / 2. - ix * size / 2., sy = ( pad.y0 + pad.y1 ) / 2. - iy * size / 2.;
                    for ( double d = 0; d < 400; d += 2 )
                    {
                        bool all3 = true;
                        for ( double off: { -6.0, 0.0, 6.0 } )
                        {
                            all3 = all3 && covered( sx + ix * d + iy * off, sy + iy * d + ix * off );
                        }
                        if ( !all3 ) break;
                        run = d;
                    }
                }
                // the stretch ridden: the pad, swept forward
                int r = static_cast< int >( run );
                Rect ride = ix > 0 ? Rect{ pad.x0, pad.y0, pad.x1 + r, pad.y1 } : ix < 0 ? Rect{ pad.x0 - r, pad.y0, pad.x1, pad.y1 } :
                            iy > 0 ? Rect{ pad.x0, pad.y0, pad.x1, pad.y1 + r } : Rect{ pad.x0, pad.y0 - r, pad.x1, pad.y1 };
                bool crosses = false;
                for ( auto const & c: copies( ride ) )
                {
                    crosses = crosses || ( !( c.x0 == ride.x0 && c.y0 == ride.y0 && c.x1 == ride.x1 && c.y1 == ride.y1 ) && c.Overlaps( ride, 6 ) );
                }
                if ( run >= 84 && !crosses && inPart( pad ) && clear( pad, 2, s_floor1 - .1 ) && clear( gapStrip, 0, s_floor1 - .1 ) &&
                     clear( approach, 0, 1 ) && apart( pad, 24 ) )
                {
                    // it works for cycles driving in under the deck
                    static const int inward[4][2] = { { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 0 } };
                    piece( 'i', pad, 0, inward[side][0], inward[side][1], 4, 0, 0 );
                    ++inverts;
                }
            }
        }

        // all of them turned into every part of the map
        for ( int quarter = 0; quarter < 4; quarter += step )
        {
            for ( auto const & sf: pieces )
            {
                Surface turned;
                for ( auto const & c: sf )
                {
                    turned.push_back( Rotate( c, quarter ) );
                }
                turned.zone = sf.zone;
                turned.a = sf.a; turned.b = sf.b; turned.c = sf.c;
                turned.dx = sf.dx; turned.dy = sf.dy;
                for ( int i = 0; i < quarter; ++i )
                {
                    int ox = turned.dx;
                    turned.dx = -turned.dy;
                    turned.dy = ox;
                }
                all.push_back( turned );
            }
        }
    }

    if ( summary )
    {
        static char const * const middleNames[] = { "building", "valley", "plateau", "open" };
        char buf[300];
        std::snprintf( buf, sizeof( buf ), "%d floors, %s symmetry, middle: %s, %d structures and %d walkway pieces per part (%d not linked), %s, per part %d boost, %d launch pad, %d gravity pad, %d surfaces",
                       haveSecond ? 3 : 2, turns == 4 ? "4-fold" : "2-fold", middleNames[ middleKind ],
                       static_cast< int >( placed.size() ) - 2, static_cast< int >( walks.size() ), unlinked,
                       trapWalk >= 0 ? "a walkway piece drops" : ( haveTraps ? "holes open" : "no traps" ),
                       boosts, launches, inverts, static_cast< int >( all.size() ) );
        *summary = buf;
    }
    return Format( all );
}

std::string gArenaGen::Generate( unsigned int seed, std::string * summary, bool pieces )
{
    // a map where some structure can't be joined to the others is made again from
    // seeds derived from this one; the same seed still gives the same arena everywhere
    std::string best, bestSummary;
    int bestUnlinked = 1 << 20;
    for ( unsigned int attempt = 0; attempt < 6 && bestUnlinked > 0; ++attempt )
    {
        int unlinked = 0;
        std::string text;
        std::string arena = sg_GenerateOnce( attempt == 0 ? seed : seed * 2654435761u + attempt * 40503u, &text, unlinked, pieces );
        if ( unlinked < bestUnlinked )
        {
            best = arena;
            bestSummary = text;
            bestUnlinked = unlinked;
        }
    }
    if ( summary )
    {
        *summary = bestSummary;
    }
    return best;
}
