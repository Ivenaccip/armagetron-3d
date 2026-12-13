#include "doctest.h"
#include "eTerrain.h"

#include <string>
#include <vector>

// Tests for the height model of the 3D fork (eTerrain)

namespace
{
    std::vector< eCoord > Square( REAL x0, REAL y0, REAL x1, REAL y1 )
    {
        return { eCoord( x0, y0 ), eCoord( x1, y0 ), eCoord( x1, y1 ), eCoord( x0, y1 ) };
    }
}

TEST_SUITE("eTerrain")
{
    TEST_CASE("a terrain without surfaces is flat")
    {
        eTerrain terrain;
        CHECK( terrain.IsFlat() );
        CHECK( terrain.HeightAt( eCoord( 10, 10 ) ) == 0 );
        int index = 5;
        CHECK( terrain.Support( eCoord( 1, 1 ), 3, index ) == 0 );
        CHECK( index == -1 );
        CHECK( terrain.FirstCrossing( eCoord( 0, 0 ), eCoord( 10, 0 ) ) == 2 );
    }

    TEST_CASE("vertical play makes a terrain without surfaces non-flat")
    {
        eTerrain terrain;
        terrain.SetVerticalPlay( true );
        CHECK( !terrain.IsFlat() );
        CHECK( terrain.HeightAt( eCoord( 10, 10 ) ) == 0 );
    }

    TEST_CASE("vertical overlap")
    {
        CHECK( eTerrain::VerticalOverlap( 0, 1, 0, 1 ) );
        CHECK( eTerrain::VerticalOverlap( 0, 1, .5, 1.5 ) );
        CHECK( !eTerrain::VerticalOverlap( 0, 1, 1, 2 ) );   // on top passes
        CHECK( !eTerrain::VerticalOverlap( 2, 3, 0, 1 ) );
    }

    TEST_CASE("raised platform")
    {
        eTerrain terrain;
        terrain.AddSurface( eTerrainSurface( Square( 0, 0, 10, 10 ), 0, 0, 4 ) );
        CHECK( !terrain.IsFlat() );
        CHECK( terrain.HeightAt( eCoord( 5, 5 ) ) == doctest::Approx( 4 ) );
        CHECK( terrain.HeightAt( eCoord( 15, 5 ) ) == 0 );

        int index;
        // from above, you land on it
        CHECK( terrain.Support( eCoord( 5, 5 ), 6, index ) == doctest::Approx( 4 ) );
        CHECK( index == 0 );
        // from below, you drive under it
        CHECK( terrain.Support( eCoord( 5, 5 ), 0, index ) == 0 );
        CHECK( index == -1 );
        // boundary crossing
        CHECK( terrain.FirstCrossing( eCoord( -5, 5 ), eCoord( 5, 5 ) ) == doctest::Approx( .5 ) );
    }

    TEST_CASE("ramp")
    {
        eTerrain terrain;
        // rises from 0 at x=0 to 2 at x=10
        terrain.AddSurface( eTerrainSurface( Square( 0, 0, 10, 10 ), .2, 0, 0 ) );
        CHECK( terrain.HeightAt( eCoord( 5, 3 ) ) == doctest::Approx( 1 ) );
        CHECK( terrain.SupportSlope( 0, eCoord( 1, 0 ) ) == doctest::Approx( .2 ) );
        CHECK( terrain.SupportSlope( 0, eCoord( 0, 1 ) ) == doctest::Approx( 0 ) );
        CHECK( terrain.SupportSlope( -1, eCoord( 1, 0 ) ) == 0 );
    }

    TEST_CASE("bridge over the ground")
    {
        eTerrain terrain;
        terrain.AddSurface( eTerrainSurface( Square( 0, 0, 10, 10 ), 0, 0, 3 ) );
        CHECK( terrain.HeightBelow( eCoord( 5, 5 ), 1 ) == 0 );
        CHECK( terrain.HeightBelow( eCoord( 5, 5 ), 3 ) == doctest::Approx( 3 ) );
        CHECK( terrain.LowestBetween( eCoord( 5, 5 ), 0, 10 ) == doctest::Approx( 3 ) );
    }

    TEST_CASE("polygon containment")
    {
        eTerrainSurface triangle( { eCoord( 0, 0 ), eCoord( 10, 0 ), eCoord( 0, 10 ) }, 0, 0, 1 );
        CHECK( triangle.Contains( eCoord( 2, 2 ) ) );
        CHECK( !triangle.Contains( eCoord( 8, 8 ) ) );
    }

    TEST_CASE("surfaces from corner heights")
    {
        eTerrainSurface surface;
        REQUIRE( eTerrain::MakeSurface( Square( 0, 0, 10, 10 ), { 0, 2, 2, 0 }, surface ) );
        CHECK( surface.A() == doctest::Approx( .2 ) );
        CHECK( surface.B() == doctest::Approx( 0 ) );
        CHECK( surface.C() == doctest::Approx( 0 ) );
        CHECK( !eTerrain::MakeSurface( { eCoord( 0, 0 ), eCoord( 1, 1 ), eCoord( 2, 2 ) }, { 0, 0, 0 }, surface ) );
    }

    TEST_CASE("surfaces from text")
    {
        eTerrain terrain;
        std::string errors;
        int added = terrain.AddSurfaces( "0,0,4 10,0,4 10,10,4 0,10,4; 0,0,0 1,1,0 bad", 2, errors );
        CHECK( added == 1 );
        CHECK( errors.size() > 0 );
        CHECK( terrain.HeightAt( eCoord( 15, 15 ) ) == doctest::Approx( 4 ) );
        CHECK( terrain.HeightAt( eCoord( 25, 15 ) ) == 0 );

        eTerrain slashes;
        errors.clear();
        CHECK( slashes.AddSurfaces( "0,0,0/10,0,2/10,10,2/0,10,0", 1, errors ) == 1 );
        CHECK( errors.empty() );
        CHECK( slashes.HeightAt( eCoord( 5, 5 ) ) == doctest::Approx( 1 ) );
    }

    TEST_CASE("flight parabola")
    {
        eVerticalState state;
        state.airborne = true;
        state.t0 = 1;
        state.z0 = 2;
        state.vz0 = 10;
        CHECK( state.FlightZ( 1, 20 ) == doctest::Approx( 2 ) );
        CHECK( state.FlightZ( 1.5, 20 ) == doctest::Approx( 2 + 5 - 2.5 ) );
        CHECK( state.FlightVZ( 1.5, 20 ) == doctest::Approx( 0 ) );
    }

    TEST_CASE("height interpolation")
    {
        CHECK( eTerrain::Lerp( 0, 0, 10, 2, 5 ) == doctest::Approx( 1 ) );
        CHECK( eTerrain::Lerp( 3, 1, 3, 1, 3 ) == doctest::Approx( 1 ) );
    }
}
