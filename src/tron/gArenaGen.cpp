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
#include <vector>

namespace
{
    // layout of the generated part, in map coordinates of the default square
    // map (0 to 500). The spawn points lie outside, at 50 and 100 from the
    // border, so cycles always start on flat ground.
    const int    s_cells    = 10;     // cells per side
    const double s_origin   = 120;    // lower left corner of the grid
    const double s_cellSize = 26;     // size of a cell
    const double s_level    = 1.5;    // height of one level (slope 1.5 / 26: under 0.1)
    const int    s_maxLevel = 2;      // levels go from -2 to +2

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

        //! integer in [0, max)
        int Get( int max )
        {
            return max > 0 ? static_cast< int >( Next() % static_cast< unsigned int >( max ) ) : 0;
        }

    private:
        unsigned int state_;
    };

    // a hill (level > 0) or valley (level < 0) around a rectangle of grid corners
    struct Feature
    {
        int i0, j0, i1, j1;
        int level;
    };

    // distance between grid corner (i, j) and a feature's rectangle, counting diagonal steps as one
    int Distance( Feature const & f, int i, int j )
    {
        int dx = std::max( 0, std::max( f.i0 - i, i - f.i1 ) );
        int dy = std::max( 0, std::max( f.j0 - j, j - f.j1 ) );
        return std::max( dx, dy );
    }

    int Distance( Feature const & a, Feature const & b )
    {
        int dx = std::max( 0, std::max( a.i0 - b.i1, b.i0 - a.i1 ) );
        int dy = std::max( 0, std::max( a.j0 - b.j1, b.j0 - a.j1 ) );
        return std::max( dx, dy );
    }

    // +1 if a cell rises above the ground, -1 if it sinks below it, 0 if it is flat ground
    int Sign( int a, int b, int c, int d )
    {
        if ( a > 0 || b > 0 || c > 0 || d > 0 )
        {
            return 1;
        }
        if ( a < 0 || b < 0 || c < 0 || d < 0 )
        {
            return -1;
        }
        return 0;
    }

    std::string Corner( double x, double y, int level )
    {
        char buf[64];
        std::snprintf( buf, sizeof( buf ), "%g,%g,%.1f", x, y, level * s_level );
        return buf;
    }

    double X( int i ) { return s_origin + i * s_cellSize; }
    double Y( int j ) { return s_origin + j * s_cellSize; }
}

std::string gArenaGen::Generate( unsigned int seed )
{
    Random random( seed );

    // 1. place hills and valleys. Corners within a feature's reach rise (or sink)
    // one level per step towards it. Hills and valleys keep apart, so a rising
    // corner never touches a sinking one, and the border of the grid stays at 0.
    std::vector< Feature > features;
    int wanted = 3 + random.Get( 4 );
    for ( int n = 0; n < wanted; ++n )
    {
        for ( int attempt = 0; attempt < 60; ++attempt )
        {
            Feature f;
            int magnitude = 1 + random.Get( s_maxLevel );
            // the first one is a hill, the second a valley, then either
            bool up = n == 0 ? true : ( n == 1 ? false : random.Get( 2 ) == 0 );
            f.level = up ? magnitude : -magnitude;

            int width  = random.Get( 3 );
            int height = random.Get( 3 );
            int low    = magnitude;                      // keep the reach inside the grid
            int highI  = s_cells - magnitude - width;
            int highJ  = s_cells - magnitude - height;
            if ( highI < low || highJ < low )
            {
                continue;
            }
            f.i0 = low + random.Get( highI - low + 1 );
            f.j0 = low + random.Get( highJ - low + 1 );
            f.i1 = f.i0 + width;
            f.j1 = f.j0 + height;

            bool fits = true;
            for ( auto const & other: features )
            {
                if ( ( other.level > 0 ) != ( f.level > 0 ) &&
                     Distance( f, other ) < std::abs( f.level ) + std::abs( other.level ) )
                {
                    fits = false;
                    break;
                }
            }
            if ( fits )
            {
                features.push_back( f );
                break;
            }
        }
    }

    // 2. level of every grid corner
    std::vector< std::vector< int > > level( s_cells + 1, std::vector< int >( s_cells + 1, 0 ) );
    for ( int i = 0; i <= s_cells; ++i )
    {
        for ( int j = 0; j <= s_cells; ++j )
        {
            int up = 0, down = 0;
            for ( auto const & f: features )
            {
                int reach = std::abs( f.level ) - Distance( f, i, j );
                if ( reach <= 0 )
                {
                    continue;
                }
                if ( f.level > 0 )
                {
                    up = std::max( up, reach );
                }
                else
                {
                    down = std::max( down, reach );
                }
            }
            level[i][j] = up > 0 ? up : -down;
        }
    }

    // 3. surfaces, row by row. Flat or evenly sloped cells are quads, and runs of
    // them on the same plane are merged; the other cells become two triangles.
    std::string out;
    auto add = [&]( std::string const & surface )
    {
        if ( !out.empty() )
        {
            out += ";";
        }
        out += surface;
    };

    for ( int j = 0; j < s_cells; ++j )
    {
        int i = 0;
        while ( i < s_cells )
        {
            int a = level[i][j], b = level[i+1][j], c = level[i+1][j+1], d = level[i][j+1];
            bool zero   = a == 0 && b == 0 && c == 0 && d == 0;
            bool planar = a + c == b + d;

            if ( zero )
            {
                ++i; // plain ground
                continue;
            }

            if ( planar )
            {
                // extend the run while the next cell continues the same plane on the
                // same side of the ground (a raised and a sunken part must stay apart)
                int slope = b - a;
                int sign = Sign( a, b, c, d );
                int end = i + 1;
                while ( end < s_cells )
                {
                    int na = level[end][j], nb = level[end+1][j], nc = level[end+1][j+1], nd = level[end][j+1];
                    if ( na + nc != nb + nd || nb - na != slope || Sign( na, nb, nc, nd ) != sign )
                    {
                        break;
                    }
                    ++end;
                }
                add( Corner( X( i ), Y( j ), a ) + "/" +
                     Corner( X( end ), Y( j ), level[end][j] ) + "/" +
                     Corner( X( end ), Y( j + 1 ), level[end][j+1] ) + "/" +
                     Corner( X( i ), Y( j + 1 ), d ) );
                i = end;
                continue;
            }

            // two triangles, split along the diagonal from (i, j) to (i+1, j+1);
            // a triangle with all corners at 0 is plain ground
            if ( a != 0 || b != 0 || c != 0 )
            {
                add( Corner( X( i ), Y( j ), a ) + "/" +
                     Corner( X( i + 1 ), Y( j ), b ) + "/" +
                     Corner( X( i + 1 ), Y( j + 1 ), c ) );
            }
            if ( a != 0 || c != 0 || d != 0 )
            {
                add( Corner( X( i ), Y( j ), a ) + "/" +
                     Corner( X( i + 1 ), Y( j + 1 ), c ) + "/" +
                     Corner( X( i ), Y( j + 1 ), d ) );
            }
            ++i;
        }
    }

    return out;
}
