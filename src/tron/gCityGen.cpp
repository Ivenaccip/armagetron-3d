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

#include "gCityGen.h"
#include "gSeedRandom.h"

#include <algorithm>
#include <cstdio>

namespace
{
    using namespace gCityGen;

    int const s_size = 11;                  // cells per side
    int const s_dx[4] = { 0, 1, 0, -1 };    // north, east, south, west
    int const s_dy[4] = { 1, 0, -1, 0 };

    int Opposite( int side ) { return ( side + 2 ) % 4; }

    // The southern half of a zone, from the ring road in the south to the row in the middle; the
    // rest is the same after half a turn. Whoever plays starts at S and rides north.
    //   .  street            #  tower
    //   1  roof, 3 m         2  roof, 6 m
    //   a  deck at 3 m       b  deck at 6 m      X  both     B  deck at 6 m over a roof at 3 m
    //   ^ > v <  ramp from the street to the first floor, climbing north, east, south, west
    //   n e s w  ramp from the first floor to the second one
    struct Plan
    {
        Terrain terrain;
        char const * rows[ s_size / 2 + 1 ];
    };

    Plan const s_plans[] =
    {
        // a canyon that opens between two blocks
        { Alleys,  { "...........",
                     ".>1e2.2w1<.",
                     ".#1#2S2#1#.",
                     ".11<b.b>11.",
                     ".a..b.b..a.",
                     ".11.222.11." } },
        // a pinwheel
        { Alleys,  { "...........",
                     ".11a1<.111.",
                     ".1#.n#Sn#1.",
                     ".a..2bb221.",
                     ".1^.2...>1.",
                     ".11.2b2.11." } },
        // wide stairs to the summit, a terrace on both sides
        { Levels,  { "...........",
                     ".1^.....^1.",
                     ".11..S..11.",
                     ".1n.^^^.n1.",
                     ".12.nnn.21.",
                     ".12b222b21." } },
        // a valley, its slopes climb to both sides
        { Levels,  { "...........",
                     ".2w1...1e2.",
                     ".2#1<S>1#2.",
                     ".221...122.",
                     ".#21aaa12#.",
                     ".#2Bb2bB2#." } },
        // islands around one that is higher
        { Bridges, { "...........",
                     ".##.....##.",
                     ".>1..S..1<.",
                     "..aa1^1aa..",
                     ".#n.nnn.n#.",
                     ".#2b222b2#." } },
        // a square of bridges, and two high ones across all of it
        { Bridges, { "...........",
                     ".1<.....>1.",
                     ".n#..S..#n.",
                     ".22bbbbb22.",
                     ".##1aaa1##.",
                     "..>1.#.1<.." } },
        // walks along the avenue, from tower to tower
        { Avenues, { "...........",
                     ".##^...^##.",
                     ".##1.S.1##.",
                     ".2w1<.>1e2.",
                     ".22BbbbB22.",
                     ".##1aaa1##." } },
        // a highway in the middle of the avenue
        { Avenues, { "...........",
                     ".##.....##.",
                     ".##^.S.^##.",
                     ".2w1.^.1e2.",
                     ".2#1aaa1#2.",
                     ".22BbXbB22." } },
        // a gate, and walks on both sides of the bowl
        { Plaza,   { "...........",
                     ".>1e2b2w1<.",
                     ".#1<.S.>1#.",
                     ".#n.....n#.",
                     ".#2.....2#.",
                     "..bbbbbbb.." } },
    };

    // heights of the towers, by terrain
    int const s_low[ TerrainCount ] = { 9, 12, 12, 18, 12 }, s_high[ TerrainCount ] = { 21, 27, 27, 42, 24 };

    Cell Read( char c )
    {
        Cell cell;
        static char const ramps[] = "^>v<nesw";
        for ( int i = 0; i < 8; ++i )
        {
            if ( ramps[i] == c )
            {
                cell.kind = Ramp;
                cell.side = i % 4;
                cell.floor = 1 + i / 4;
            }
        }
        switch ( c )
        {
        case '#': cell.kind = Tower; break;
        case '1': cell.kind = Roof; cell.floor = 1; break;
        case '2': cell.kind = Roof; cell.floor = 2; break;
        case 'B': cell.kind = Roof; cell.floor = 1; cell.decks = 2; break;
        case 'a': cell.decks = 1; break;
        case 'b': cell.decks = 2; break;
        case 'X': cell.decks = 3; break;
        }
        cell.height = cell.floor * FloorHeight;
        return cell;
    }

    void MakeCells( Zone & zone, Plan const & plan, gSeedRandom & random )
    {
        int const n = zone.size;
        zone.cells.assign( n * n, Cell() );
        int startX = n / 2, startY = 1;
        for ( int c = 0; c <= n * n / 2; ++c )
        {
            char const sign = plan.rows[ c / n ][ c % n ];
            if ( sign == 'S' )
            {
                startX = c % n;
                startY = c / n;
            }
            Cell & cell = zone.cells[c], & other = zone.cells[ n * n - 1 - c ];
            cell = Read( sign );
            if ( c < n * n / 2 )
            {
                other = cell;
                other.side = Opposite( cell.side );
            }
        }

        // the same plan, seen from another side
        bool const mirror = random.Range( 0, 1 ) != 0, turn = random.Range( 0, 1 ) != 0;
        int startSide = 0;
        std::vector< Cell > const before = zone.cells;
        for ( int c = 0; c < n * n; ++c )
        {
            Cell cell = before[c];
            int x = c % n, y = c / n;
            if ( mirror )
            {
                x = n - 1 - x;
                cell.side = ( 4 - cell.side ) % 4;
            }
            if ( turn )
            {
                // a quarter to the right
                int const old = x;
                x = y;
                y = n - 1 - old;
                cell.side = ( cell.side + 1 ) % 4;
            }
            zone.cells[ y * n + x ] = cell;
        }
        if ( mirror )
        {
            startX = n - 1 - startX;
        }
        if ( turn )
        {
            int const old = startX;
            startX = startY;
            startY = n - 1 - old;
            startSide = 1;
        }
        zone.starts[0] = Start{ ( startX + .5 ) * zone.cell, ( startY + .5 ) * zone.cell, s_dx[ startSide ], s_dy[ startSide ] };
        zone.starts[1] = Start{ 500 - zone.starts[0].x, 500 - zone.starts[0].y, -s_dx[ startSide ], -s_dy[ startSide ] };
    }

    // towers take one or two cells
    void MakeTowers( Zone & zone, Terrain terrain, gSeedRandom & random )
    {
        int const n = zone.size;
        for ( int c = 0; c < n * n / 2; ++c )
        {
            Cell & cell = zone.cells[c];
            if ( cell.kind == Tower )
            {
                // (whole floors)
                cell.height = random.Range( s_low[ terrain ] / 3, s_high[ terrain ] / 3 ) * 3;
                cell.lot = random.Range( 1, 1 << 20 ) * 2;
                for ( int next: { c - 1, c - n } )
                {
                    Cell const & other = zone.cells[ next ];
                    // (never the same one twice, so they are not longer than two cells)
                    bool const alone = other.kind == Tower && zone.cells[ next - 1 ].lot != other.lot && zone.cells[ next - n ].lot != other.lot &&
                                       zone.cells[ next - n + 1 ].lot != other.lot;
                    if ( alone )
                    {
                        cell.height = other.height;
                        cell.lot = other.lot;
                        break;
                    }
                }
            }
        }
        // (the same for both halves; one in the middle stands alone)
        for ( int c = 0; c < n * n / 2; ++c )
        {
            Cell & other = zone.cells[ n * n - 1 - c ];
            other.height = zone.cells[c].height;
            other.lot = zone.cells[c].lot ? zone.cells[c].lot + 1 : 0;
        }
        Cell & middle = zone.cells[ n * n / 2 ];
        if ( middle.kind == Tower )
        {
            middle.height = s_high[ terrain ] / 3 * 3 + 12;
            middle.lot = 1 << 22;
        }
    }

    // how high the solid part of a cell is at one of its sides
    int Edge( Cell const & cell, int side )
    {
        return cell.kind == Ramp && side == Opposite( cell.side ) ? cell.height - FloorHeight : cell.height;
    }

    // true if riders on the cell are lower than its edge there
    bool Trench( Cell const & cell, int side )
    {
        return cell.kind == Ramp && side % 2 != cell.side % 2;
    }

    // how high a cell is at a corner, ramps included
    double HeightAt( Zone const & zone, int x, int y, double px, double py )
    {
        Cell const & cell = zone.At( x, y );
        if ( cell.kind != Ramp )
        {
            return cell.height;
        }
        double const up = ( px / zone.cell - x - .5 ) * s_dx[ cell.side ] + ( py / zone.cell - y - .5 ) * s_dy[ cell.side ];
        return cell.height - FloorHeight * ( .5 - up );
    }

    // what is solid ends in walls. They end at the corners of the cells, so walls only ever meet
    // at their ends
    void MakeWalls( Zone & zone )
    {
        int const n = zone.size;
        for ( int y = 0; y < n; ++y )
        {
            for ( int x = 0; x < n; ++x )
            {
                // to the cells in the north and in the east
                for ( int d = 0; d < 2; ++d )
                {
                    int const nx = x + s_dx[d], ny = y + s_dy[d];
                    if ( !zone.Inside( nx, ny ) )
                    {
                        continue;
                    }
                    Cell const & a = zone.At( x, y ), & b = zone.At( nx, ny );
                    int const ha = Edge( a, d ), hb = Edge( b, Opposite( d ) );
                    bool const ta = Trench( a, d ), tb = Trench( b, Opposite( d ) );
                    // (next to each other, two ramps that climb the same way are a wide one)
                    bool const alike = ta == tb && ( !ta || ( a.side == b.side && a.floor == b.floor ) );
                    if ( ( a.kind == Tower && b.kind == Tower ) || ( ha == hb && ( !ha || alike ) ) )
                    {
                        continue;
                    }
                    // it belongs to the higher one, or to the one that is no ramp
                    bool const first = ha != hb ? ha > hb : tb;
                    Cell const & high = first ? a : b, & low = first ? b : a;
                    Wall w;
                    w.x0 = nx * zone.cell;
                    w.y0 = ny * zone.cell;
                    w.x1 = w.x0 + ( d == 0 ? zone.cell : 0 );
                    w.y1 = w.y0 + ( d == 1 ? zone.cell : 0 );
                    w.height = std::max( ha, hb );
                    w.low = ( first ? tb : ta ) ? low.height - FloorHeight : std::min( ha, hb );
                    w.inside = first ? y * n + x : ny * n + nx;
                    w.over = high.kind != Tower;
                    for ( int i = 0; i < 2; ++i )
                    {
                        double const px = i ? w.x1 : w.x0, py = i ? w.y1 : w.y0;
                        double const ends[2] = { HeightAt( zone, x, y, px, py ), HeightAt( zone, nx, ny, px, py ) };
                        w.foot[i] = ends[ first ];
                        // (between two ramps that climb in different ways, as high as both)
                        bool const slope = ( first ? ta : tb ) && !( ha == hb && ta && tb );
                        w.top[i] = slope ? ends[ !first ] + RailHeight : w.height;
                    }
                    if ( w.Rail() )
                    {
                        w.height += 1;
                    }
                    zone.walls.push_back( w );
                }
            }
        }
    }

    void AddSurface( std::string & text, double const corners[4][3] )
    {
        if ( !text.empty() )
        {
            text += ";";
        }
        for ( int i = 0; i < 4; ++i )
        {
            char buf[64];
            std::snprintf( buf, sizeof( buf ), "%s%.2f,%.2f,%g", i ? "/" : "", corners[i][0], corners[i][1], corners[i][2] );
            text += buf;
        }
    }

    // a strip across a cell in direction d, with its heights at the beginning and at the end
    void AddStrip( std::string & text, double x, double y, int d, double halfLength, double halfWidth, double z0, double z1 )
    {
        double const ax = s_dx[d] * halfLength, ay = s_dy[d] * halfLength;
        double const bx = -s_dy[d] * halfWidth, by = s_dx[d] * halfWidth;
        double const corners[4][3] =
        {
            { x - ax - bx, y - ay - by, z0 }, { x + ax - bx, y + ay - by, z1 },
            { x + ax + bx, y + ay + by, z1 }, { x - ax + bx, y - ay + by, z0 },
        };
        AddSurface( text, corners );
    }

    // pads lie where they lead somewhere: turbos where it goes straight on for long, jumps before
    // roofs and before gaps between them, the other two on the roofs, for who climbs
    void MakePads( Zone & zone, gSeedRandom & random )
    {
        int const n = zone.size;
        std::vector< char > taken( n * n, 0 );
        auto take = [&]( int x, int y )
        {
            if ( zone.Inside( x, y ) )
            {
                taken[ y * n + x ] = taken[ n * n - 1 - y * n - x ] = 1;
            }
        };
        for ( int i = -1; i <= 2; ++i )
        {
            Start const & s = zone.starts[0];
            take( int( s.x / zone.cell ) + s.dx * i, int( s.y / zone.cell ) + s.dy * i );
        }
        auto stands = [&]( int x, int y, int floor )
        {
            return zone.Inside( x, y ) && ( floor ? zone.HasFloor( x, y, floor ) : zone.At( x, y ).kind == Street );
        };
        // nothing over that floor
        auto open = [&]( int x, int y, int floor )
        {
            return zone.Inside( x, y ) && zone.At( x, y ).height <= floor * FloorHeight && zone.At( x, y ).decks >> floor == 0;
        };
        // room behind the place where a jump ends: more of that floor, or a way down
        auto after = [&]( int x, int y, int floor )
        {
            return stands( x, y, floor ) || ( open( x, y, floor ) && zone.At( x, y ).kind != Ramp );
        };
        auto add = [&]( Pad pad )
        {
            zone.pads.push_back( pad );
            pad.x = 500 - pad.x;
            pad.y = 500 - pad.y;
            pad.dx = -pad.dx;
            pad.dy = -pad.dy;
            zone.pads.push_back( pad );
        };

        struct Place { int x, y, d, floor, target, cells; };
        static int const s_count[ PadCount ] = { 2, 2, 1, 1 };
        for ( int kind: { Jump, Turbo, Nitro, Shield } )
        {
            std::vector< Place > places, less;
            for ( int c = 0; c < n * n / 2; ++c )
            {
                int const x = c % n, y = c / n;
                bool const ring = !x || !y || x == n - 1;
                for ( int floor = 0; floor <= 2; ++floor )
                {
                    if ( !stands( x, y, floor ) )
                    {
                        continue;
                    }
                    if ( kind == Nitro || kind == Shield )
                    {
                        if ( floor )
                        {
                            ( floor == ( kind == Nitro ? 2 : 1 ) ? places : less ).push_back( Place{ x, y, 0, floor, floor, 0 } );
                        }
                        continue;
                    }
                    for ( int d = 0; d < 4; ++d )
                    {
                        auto cx = [&]( int i ) { return x + s_dx[d] * i; };
                        auto cy = [&]( int i ) { return y + s_dy[d] * i; };
                        if ( !stands( cx( -1 ), cy( -1 ), floor ) )
                        {
                            continue;
                        }
                        if ( kind == Turbo )
                        {
                            bool fine = true;
                            for ( int i = 1; i <= 4; ++i )
                            {
                                fine = fine && stands( cx( i ), cy( i ), floor );
                            }
                            if ( fine )
                            {
                                ( ring ? less : places ).push_back( Place{ x, y, d, floor, floor, 0 } );
                            }
                            continue;
                        }
                        if ( !open( x, y, floor ) )
                        {
                            continue;
                        }
                        for ( int target = floor + 1; target <= 2; ++target )
                        {
                            // (two floors up, fast riders fly farther)
                            bool const room = target == floor + 1 ? after( cx( 2 ), cy( 2 ), target ) : stands( cx( 2 ), cy( 2 ), target );
                            if ( room && stands( cx( 1 ), cy( 1 ), target ) && open( cx( 1 ), cy( 1 ), target ) )
                            {
                                places.push_back( Place{ x, y, d, floor, target, 1 } );
                            }
                        }
                        // over a street
                        if ( floor && !stands( cx( 1 ), cy( 1 ), floor ) && open( cx( 1 ), cy( 1 ), floor ) &&
                             zone.At( cx( 1 ), cy( 1 ) ).height < floor * FloorHeight &&
                             stands( cx( 2 ), cy( 2 ), floor ) && after( cx( 3 ), cy( 3 ), floor ) && open( cx( 2 ), cy( 2 ), floor ) )
                        {
                            places.push_back( Place{ x, y, d, floor, floor, 2 } );
                        }
                    }
                }
            }
            int count = s_count[ kind ];
            for ( std::vector< Place > * list: { &places, &less } )
            {
                while ( count > 0 && !list->empty() )
                {
                    int const pick = random.Range( 0, int( list->size() ) - 1 );
                    Place const p = ( *list )[ pick ];
                    list->erase( list->begin() + pick );
                    bool fine = true;
                    for ( int i = 0; i <= p.cells; ++i )
                    {
                        fine = fine && !taken[ ( p.y + s_dy[ p.d ] * i ) * n + p.x + s_dx[ p.d ] * i ];
                    }
                    if ( !fine )
                    {
                        continue;
                    }
                    // (none right next to it)
                    for ( int d = 0; d < 4; ++d )
                    {
                        take( p.x + s_dx[d], p.y + s_dy[d] );
                    }
                    for ( int i = 0; i <= p.cells; ++i )
                    {
                        take( p.x + s_dx[ p.d ] * i, p.y + s_dy[ p.d ] * i );
                    }
                    // jumps lie at the near end of their cell, to be high enough at the wall
                    double const back = kind == Jump ? .3 : 0;
                    add( Pad{ PadKind( kind ), ( p.x + .5 - back * s_dx[ p.d ] ) * zone.cell, ( p.y + .5 - back * s_dy[ p.d ] ) * zone.cell,
                              s_dx[ p.d ], s_dy[ p.d ], p.floor, p.target, kind == Jump ? ( back + .5 + p.cells - 1 + .75 ) * zone.cell : 0 } );
                    --count;
                }
            }
        }
    }

    void AddPad( Zone & zone, Pad const & pad )
    {
        char buf[96];
        switch ( pad.kind )
        {
        case Turbo: std::snprintf( buf, sizeof( buf ), ";@b0,0,0,%d,%d/", pad.dx, pad.dy ); break;
        case Jump: std::snprintf( buf, sizeof( buf ), ";@l%d,%d,%.2f,%d/", pad.dx, pad.dy, pad.distance, pad.target * FloorHeight ); break;
        case Nitro: std::snprintf( buf, sizeof( buf ), ";@n/" ); break;
        default: std::snprintf( buf, sizeof( buf ), ";@s/" ); break;
        }
        std::string text;
        int const d = pad.dx ? 1 : 0;
        AddStrip( text, pad.x, pad.y, d, pad.Length() * zone.cell / 2, pad.Width() * zone.cell / 2, pad.floor * FloorHeight, pad.floor * FloorHeight );
        zone.surfaces += buf + text;
    }

    void MakeSurfaces( Zone & zone, Terrain terrain )
    {
        int const n = zone.size;
        double const half = zone.cell / 2;
        for ( int y = 0; y < n; ++y )
        {
            for ( int x = 0; x < n; ++x )
            {
                Cell const & cell = zone.At( x, y );
                double const mx = ( x + .5 ) * zone.cell, my = ( y + .5 ) * zone.cell;
                if ( cell.kind == Ramp )
                {
                    AddStrip( zone.surfaces, mx, my, cell.side, half, half, cell.height - FloorHeight, cell.height );
                }
            }
        }
        for ( int floor = 1; floor <= 2; ++floor )
        {
            double const top = floor * FloorHeight;
            std::vector< char > done( n * n, 0 );
            // cells with floor from side to side go together, in rectangles as big as possible
            auto full = [&]( int x, int y )
            {
                return zone.HasFloor( x, y, floor ) && !done[ y * n + x ] && zone.DeckWidth( x, y, floor, false ) == 1 && zone.DeckWidth( x, y, floor, true ) == 1;
            };
            for ( int c = 0; c < n * n; ++c )
            {
                int const x = c % n, y = c / n;
                if ( !zone.HasFloor( x, y, floor ) || done[c] )
                {
                    continue;
                }
                int x1 = x + 1, y1 = y + 1;
                if ( full( x, y ) )
                {
                    while ( full( x1, y ) )
                    {
                        ++x1;
                    }
                    for ( bool more = true; more; )
                    {
                        for ( int i = x; i < x1; ++i )
                        {
                            more = more && full( i, y1 );
                        }
                        y1 += more;
                    }
                }
                for ( int i = y; i < y1; ++i )
                {
                    std::fill( done.begin() + i * n + x, done.begin() + i * n + x1, 1 );
                }
                AddStrip( zone.surfaces, ( x + x1 ) * half, ( y + y1 ) * half, 0, ( y1 - y ) * half * zone.DeckWidth( x, y, floor, false ),
                          ( x1 - x ) * half * zone.DeckWidth( x, y, floor, true ), top, top );
            }
        }
        if ( terrain == Plaza )
        {
            // a shallow bowl, like a shell
            double const outer = zone.cell * 1.9, inner = zone.cell * .8, m = 250;
            double const floor[4][3] = { { m - inner, m - inner, -3 }, { m + inner, m - inner, -3 }, { m + inner, m + inner, -3 }, { m - inner, m + inner, -3 } };
            AddSurface( zone.surfaces, floor );
            for ( int i = 0; i < 4; ++i )
            {
                double const sx[4] = { -1, 1, 1, -1 }, sy[4] = { -1, -1, 1, 1 };
                int const j = ( i + 1 ) % 4;
                double const side[4][3] =
                {
                    { m + sx[i] * outer, m + sy[i] * outer, 0 }, { m + sx[j] * outer, m + sy[j] * outer, 0 },
                    { m + sx[j] * inner, m + sy[j] * inner, -3 }, { m + sx[i] * inner, m + sy[i] * inner, -3 },
                };
                AddSurface( zone.surfaces, side );
            }
        }
    }
}

bool gCityGen::Zone::HasFloor( int x, int y, int floor ) const
{
    if ( !Inside( x, y ) )
    {
        return false;
    }
    Cell const & cell = At( x, y );
    return ( cell.kind == Roof && cell.floor == floor ) || ( cell.decks & floor );
}

double gCityGen::Zone::DeckWidth( int x, int y, int floor, bool eastWest ) const
{
    if ( !( At( x, y ).decks & floor ) )
    {
        return 1;
    }
    // where it goes on
    auto on = [&]( int d )
    {
        int const nx = x + s_dx[d], ny = y + s_dy[d];
        if ( HasFloor( nx, ny, floor ) )
        {
            return true;
        }
        if ( !Inside( nx, ny ) || At( nx, ny ).kind != Ramp )
        {
            return false;
        }
        Cell const & ramp = At( nx, ny );
        return ( ramp.floor == floor && ramp.side == Opposite( d ) ) || ( ramp.floor == floor + 1 && ramp.side == d );
    };
    bool const along = eastWest ? on( 0 ) || on( 2 ) : on( 1 ) || on( 3 ), across = eastWest ? on( 1 ) || on( 3 ) : on( 0 ) || on( 2 );
    return along && !across ? .72 : 1;
}

gCityGen::Zone gCityGen::Generate( Terrain terrain, unsigned int seed )
{
    std::vector< Plan const * > plans;
    for ( Plan const & plan: s_plans )
    {
        if ( plan.terrain == terrain )
        {
            plans.push_back( &plan );
        }
    }
    gSeedRandom random( seed * 2654435761u + terrain * 40503u + 1 );
    Zone zone;
    zone.size = s_size;
    zone.cell = 500.0 / s_size;
    // (neighbouring seeds get different ones)
    MakeCells( zone, *plans[ seed % plans.size() ], random );
    MakeTowers( zone, terrain, random );
    MakeWalls( zone );
    MakeSurfaces( zone, terrain );
    MakePads( zone, random );
    for ( Pad const & pad: zone.pads )
    {
        AddPad( zone, pad );
    }
    return zone;
}
