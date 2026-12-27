#include "doctest.h"

#include "../tron/gCityGen.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace gCityGen;

namespace
{
    int const s_dx[4] = { 0, 1, 0, -1 }, s_dy[4] = { 1, 0, -1, 0 };

    // everything one can ride to from the ring road, without falling: by cell, and floor or ramp (3)
    std::vector< char > Reach( Zone const & z )
    {
        int const n = z.size;
        std::vector< char > seen( n * n * 4, 0 );
        std::vector< int > queue( 1, 0 );
        seen[0] = 1;
        auto stands = [&]( int x, int y, int floor ) { return floor ? z.HasFloor( x, y, floor ) : z.At( x, y ).kind == Street; };
        for ( size_t i = 0; i < queue.size(); ++i )
        {
            int const c = queue[i] / 4, at = queue[i] % 4, x = c % n, y = c / n;
            for ( int d = 0; d < 4; ++d )
            {
                int const nx = x + s_dx[d], ny = y + s_dy[d];
                Cell const & here = z.At( x, y );
                int floor = at;
                if ( at == 3 )
                {
                    if ( d % 2 != here.side % 2 )
                    {
                        continue;
                    }
                    floor = d == here.side ? here.floor : here.floor - 1;
                }
                if ( !z.Inside( nx, ny ) )
                {
                    continue;
                }
                Cell const & next = z.At( nx, ny );
                int to = -1;
                if ( stands( nx, ny, floor ) )
                {
                    to = floor;
                }
                else if ( next.kind == Ramp && ( ( next.side == d && next.floor == floor + 1 ) || ( next.side == ( d + 2 ) % 4 && next.floor == floor ) ) )
                {
                    to = 3;
                }
                int const node = ( ny * n + nx ) * 4 + to;
                if ( to >= 0 && !seen[ node ] )
                {
                    seen[ node ] = 1;
                    queue.push_back( node );
                }
            }
        }
        return seen;
    }
}

TEST_CASE( "gCityGen zones" )
{
    for ( int terrain = 0; terrain < TerrainCount; ++terrain )
    {
        for ( unsigned int seed = 1; seed <= 24; ++seed )
        {
            CAPTURE( terrain );
            CAPTURE( seed );
            Zone const z = Generate( static_cast< Terrain >( terrain ), seed );
            int const n = z.size;
            REQUIRE( int( z.cells.size() ) == n * n );

            // all of it can be reached, and there is something on every floor
            std::vector< char > const seen = Reach( z );
            int floors[3] = { 0, 0, 0 }, ramps[3] = { 0, 0, 0 }, lost = 0;
            for ( int c = 0; c < n * n; ++c )
            {
                Cell const & cell = z.cells[c];
                if ( cell.kind == Street )
                {
                    ++floors[0];
                    lost += !seen[ c * 4 ];
                }
                if ( cell.kind == Ramp )
                {
                    ++ramps[ cell.floor ];
                    lost += !seen[ c * 4 + 3 ];
                }
                for ( int floor = 1; floor <= 2; ++floor )
                {
                    if ( z.HasFloor( c % n, c / n, floor ) )
                    {
                        ++floors[ floor ];
                        lost += !seen[ c * 4 + floor ];
                    }
                }
                // half a turn
                Cell const & other = z.cells[ n * n - 1 - c ];
                CHECK( cell.kind == other.kind );
                CHECK( cell.height == other.height );
                CHECK( cell.decks == other.decks );
            }
            CHECK( lost == 0 );
            CHECK( floors[1] >= 6 );
            CHECK( floors[2] >= 6 );
            CHECK( ramps[1] >= 4 );
            CHECK( ramps[2] >= 2 );

            // rails follow the ramps
            for ( Wall const & w: z.walls )
            {
                for ( int i = 0; i < 2; ++i )
                {
                    CHECK( w.top[i] >= w.foot[i] );
                    CHECK( w.top[i] <= w.height );
                }
                CHECK( ( !w.Rail() || z.cells[ w.inside ].kind == Ramp ) );
            }

            // pads: some of each kind, on a floor, and jumps get over the wall and land on a floor,
            // whatever the speed
            int pads[ PadCount ] = { 0, 0, 0, 0 };
            double const meters = 14.7 / z.cell, gravity = 20;
            for ( Pad const & p: z.pads )
            {
                ++pads[ p.kind ];
                int const x = int( p.x / z.cell ), y = int( p.y / z.cell );
                CHECK( ( p.floor ? z.HasFloor( x, y, p.floor ) : z.At( x, y ).kind == Street ) );
                if ( p.kind != Jump )
                {
                    continue;
                }
                double const lift = ( p.target - p.floor ) * FloorHeight, before = p.Length() * z.cell / 2;
                for ( double speed = 14; speed <= 27; speed += 1 )
                {
                    double const far = ( before + p.distance ) * meters;
                    double const least = lift > 1 ? .5 + .1 * lift : .4, t = std::min( 2.5, std::max( least, far / speed ) );
                    double const up = lift / t + gravity * t / 2;
                    double const land = speed * t / meters - before;
                    for ( double s = -before; s < land; s += z.cell / 50 )
                    {
                        double const time = ( s + before ) * meters / speed, h = p.floor * FloorHeight + up * time - gravity * time * time / 2;
                        Cell const & under = z.At( int( ( p.x + p.dx * s ) / z.cell ), int( ( p.y + p.dy * s ) / z.cell ) );
                        CHECK( h > under.height - .2 );
                    }
                    CHECK( z.HasFloor( int( ( p.x + p.dx * land ) / z.cell ), int( ( p.y + p.dy * land ) / z.cell ), p.target ) );
                }
            }
            CHECK( pads[ Turbo ] >= 2 );
            CHECK( pads[ Jump ] >= 2 );
            CHECK( pads[ Nitro ] >= 2 );
            CHECK( pads[ Shield ] >= 2 );

            // the two start in the street and not far from each other
            for ( Start const & s: z.starts )
            {
                for ( int i = 0; i < 2; ++i )
                {
                    CHECK( z.At( int( s.x / z.cell ) + i * s.dx, int( s.y / z.cell ) + i * s.dy ).kind != Tower );
                }
                CHECK( z.At( int( s.x / z.cell ), int( s.y / z.cell ) ).kind == Street );
            }
            CHECK( std::hypot( z.starts[0].x - z.starts[1].x, z.starts[0].y - z.starts[1].y ) < 6.5 * z.cell );
        }
    }
}
