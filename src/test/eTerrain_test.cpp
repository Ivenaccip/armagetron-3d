#include "doctest.h"
#include "eTerrain.h"

#include <cmath>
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

    // a bowl: floor at -6 from 20 to 80, ramps down from the ground at 0 to 100
    void AddBowl( eTerrain & terrain )
    {
        std::string errors;
        int added = terrain.AddSurfaces(
            "20,20,-6/80,20,-6/80,80,-6/20,80,-6;"
            "0,0,0/100,0,0/80,20,-6/20,20,-6;"
            "100,0,0/100,100,0/80,80,-6/80,20,-6;"
            "100,100,0/0,100,0/20,80,-6/80,80,-6;"
            "0,100,0/0,0,0/20,20,-6/20,80,-6", 1, errors );
        CHECK( added == 5 );
        CHECK( errors.empty() );
    }

    TEST_CASE("valley surfaces are recognized as sunken")
    {
        eTerrain terrain;
        CHECK_FALSE( terrain.HasValleys() );
        AddBowl( terrain );
        CHECK( terrain.HasValleys() );
        for ( int i = 0; i < terrain.SurfaceCount(); ++i )
        {
            CHECK( terrain.Surface( i ).Sunken() );
        }

        // raised surfaces and ramps that start at the ground and go up are not sunken
        std::string errors;
        terrain.AddSurfaces( "200,0,0/300,0,0/300,100,4/200,100,4", 1, errors );
        CHECK_FALSE( terrain.Surface( terrain.SurfaceCount() - 1 ).Sunken() );
    }

    TEST_CASE("the ground does not exist inside a valley")
    {
        eTerrain terrain;
        AddBowl( terrain );

        CHECK( terrain.InValley( eCoord( 50, 50 ) ) );
        CHECK_FALSE( terrain.InValley( eCoord( 150, 50 ) ) );

        // bottom of the bowl
        CHECK( terrain.HeightAt( eCoord( 50, 50 ) ) == doctest::Approx( -6 ) );
        CHECK( terrain.FloorHeight( eCoord( 50, 50 ) ) == doctest::Approx( -6 ) );
        int index = -5;
        CHECK( terrain.Support( eCoord( 50, 50 ), -6, index ) == doctest::Approx( -6 ) );
        CHECK( index == 0 );

        // halfway down the south ramp
        CHECK( terrain.HeightAt( eCoord( 50, 10 ) ) == doctest::Approx( -3 ) );
        CHECK( terrain.Support( eCoord( 50, 10 ), -3, index ) == doctest::Approx( -3 ) );
        CHECK( index == 1 );

        // outside: the ground
        CHECK( terrain.HeightAt( eCoord( 150, 50 ) ) == 0 );
        CHECK( terrain.Support( eCoord( 150, 50 ), 0, index ) == 0 );
        CHECK( index == -1 );
    }

    TEST_CASE("something falling into a valley lands on its floor, not on the ground level")
    {
        eTerrain terrain;
        AddBowl( terrain );
        int index;
        CHECK( terrain.Support( eCoord( 50, 50 ), 10, index ) == doctest::Approx( -6 ) );
        CHECK( index == 0 );
        CHECK( terrain.HeightBelow( eCoord( 50, 50 ), -1 ) == doctest::Approx( -6 ) );
    }

    TEST_CASE("valley heights are continuous across borders")
    {
        eTerrain terrain;
        AddBowl( terrain );
        int index;

        // exactly on the diagonal border between the south and the east ramp
        eCoord border( 90, 10 );
        CHECK( terrain.InValley( border ) );
        CHECK( terrain.Support( border, -1, index ) == doctest::Approx( -6 * 10 / 20.0 ) );
        CHECK( index >= 1 );

        // exactly on the border between the floor and a ramp
        CHECK( terrain.Support( eCoord( 50, 20 ), -6, index ) == doctest::Approx( -6 ) );

        // on the rim: ground level on both sides
        CHECK( terrain.HeightAt( eCoord( 50, 0 ) ) == doctest::Approx( 0 ) );
        CHECK( std::fabs( terrain.HeightAt( eCoord( 50, -.0001 ) ) ) < 1E-3 );
        CHECK( std::fabs( terrain.HeightAt( eCoord( 50, .0001 ) ) ) < 1E-3 );
    }

    TEST_CASE("ramps of a valley slope down towards the floor")
    {
        eTerrain terrain;
        AddBowl( terrain );
        // south ramp, driving north (into the bowl): going down
        CHECK( terrain.SupportSlope( 1, eCoord( 0, 1 ) ) == doctest::Approx( -.3 ) );
        // driving south (out of the bowl): going up
        CHECK( terrain.SupportSlope( 1, eCoord( 0, -1 ) ) == doctest::Approx( .3 ) );
        // the floor is level
        CHECK( terrain.SupportSlope( 0, eCoord( 1, 0 ) ) == doctest::Approx( 0 ) );
    }

    TEST_CASE("a deck over a valley carries what is above it")
    {
        eTerrain terrain;
        AddBowl( terrain );
        std::string errors;
        terrain.AddSurfaces( "40,0,2/60,0,2/60,100,2/40,100,2", 1, errors );
        int index;
        CHECK( terrain.Support( eCoord( 50, 50 ), 3, index ) == doctest::Approx( 2 ) );
        CHECK( index == 5 );
        CHECK( terrain.Support( eCoord( 50, 50 ), -5, index ) == doctest::Approx( -6 ) );
        CHECK( terrain.FloorHeight( eCoord( 50, 50 ) ) == doctest::Approx( -6 ) );
    }

    TEST_CASE("a hole in the ground opens into the void from time to time")
    {
        eTerrain terrain;
        std::string errors;
        CHECK( terrain.AddSurfaces( "!20,4,0/0,0,0/10,0,0/10,10,0/0,10,0", 1, errors ) == 1 );
        CHECK( errors.empty() );
        CHECK( terrain.HasTraps() );
        int index;
        terrain.SetTime( 5 );        // closed: like the ground
        CHECK( !terrain.InOpenHole( eCoord( 5, 5 ) ) );
        CHECK( terrain.Support( eCoord( 5, 5 ), 1, index ) == doctest::Approx( 0 ) );
        terrain.SetTime( 17 );       // open during the last 4 seconds of every 20
        CHECK( terrain.InOpenHole( eCoord( 5, 5 ) ) );
        CHECK( terrain.Support( eCoord( 5, 5 ), 1, index ) < -100 );
        CHECK( terrain.Support( eCoord( 15, 5 ), 1, index ) == doctest::Approx( 0 ) );
        terrain.SetTime( 21 );       // closed again
        CHECK( !terrain.InOpenHole( eCoord( 5, 5 ) ) );
    }

    TEST_CASE("a deck that drops away lets things fall to what is below")
    {
        eTerrain terrain;
        std::string errors;
        CHECK( terrain.AddSurfaces( "!10,3,2/0,0,3/10,0,3/10,10,3/0,10,3", 1, errors ) == 1 );
        int index;
        terrain.SetTime( 3 );        // (3 - 2) mod 10 = 1: closed
        CHECK( terrain.Support( eCoord( 5, 5 ), 4, index ) == doctest::Approx( 3 ) );
        terrain.SetTime( 10 );       // (10 - 2) mod 10 = 8 >= 10 - 3: open
        CHECK( terrain.Support( eCoord( 5, 5 ), 4, index ) == doctest::Approx( 0 ) );
        CHECK( index == -1 );
    }

    TEST_CASE("valleys have their own colors")
    {
        REAL r1, g1, b1, r2, g2, b2, r3, g3, b3, ru, gu, bu;
        eTerrain::HeightColor( -1, r1, g1, b1 );
        eTerrain::HeightColor( -2.5, r2, g2, b2 );
        eTerrain::HeightColor( -5, r3, g3, b3 );
        eTerrain::HeightColor( 1, ru, gu, bu );
        CHECK( ( r1 != r2 || g1 != g2 || b1 != b2 ) );
        CHECK( ( r2 != r3 || g2 != g3 || b2 != b3 ) );
        CHECK( ( r1 != ru || g1 != gu || b1 != bu ) );
    }

    TEST_CASE("special pieces of track are read from the arena text and carry nobody")
    {
        eTerrain terrain;
        std::string errors;
        CHECK( terrain.AddSurfaces( "0,0,3/100,0,3/100,100,3/0,100,3;"
                                    "@b,9,6,2,0,1/10,10,3/30,10,3/30,50,3/10,50,3;"
                                    "@l,1,0,40,3/-60,40,0/-40,40,0/-40,60,0/-60,60,0;"
                                    "@i,4,0,-1/40,80,0/58,80,0/58,98,0/40,98,0", 2, errors ) == 1 );
        CHECK( errors.empty() );
        REQUIRE( terrain.ZoneCount() == 3 );

        eTerrainZone const & boost = terrain.Zone( 0 );
        CHECK( boost.kind == eTerrainZone::Boost );
        CHECK( boost.dir.y == doctest::Approx( 1 ) );
        CHECK( boost.OnAt( 3 ) );        // (3 - 2) mod 9 = 1 < 6: on
        CHECK( !boost.OnAt( 9.5 ) );     // (9.5 - 2) mod 9 = 7.5: off
        CHECK( boost.TimeToSwitch( 3 ) == doctest::Approx( 5 ) );

        eTerrainZone const & launch = terrain.Zone( 1 );
        CHECK( launch.kind == eTerrainZone::Launch );
        CHECK( launch.distance == doctest::Approx( 80 ) );   // map units times the scale
        CHECK( launch.targetZ == doctest::Approx( 3 ) );

        eTerrainZone const & invert = terrain.Zone( 2 );
        CHECK( invert.kind == eTerrainZone::Invert );
        CHECK( invert.seconds == doctest::Approx( 4 ) );
        CHECK( invert.dir.y == doctest::Approx( -1 ) );

        // they lie on the deck or the ground, but nobody stands on them
        int index;
        CHECK( terrain.Support( eCoord( 40, 60 ), 10, index ) == doctest::Approx( 3 ) );
        CHECK( terrain.ZoneAt( eCoord( 40, 60 ), 3 ) == 0 );
        CHECK( terrain.ZoneAt( eCoord( 40, 60 ), 0 ) == -1 );
        CHECK( terrain.ZoneAt( eCoord( 98, 178 ), 0 ) == 2 );
    }

    TEST_CASE("the deck above is found from below")
    {
        eTerrain terrain;
        std::string errors;
        CHECK( terrain.AddSurfaces( "0,0,3/10,0,3/10,10,3/0,10,3;0,0,6/10,0,6/10,10,6/0,10,6;10,0,3/20,0,6/20,10,6/10,10,3", 1, errors ) == 3 );
        int index;
        CHECK( terrain.CeilingAbove( eCoord( 5, 5 ), 1, index ) == doctest::Approx( 3 ) );
        CHECK( index == 0 );
        CHECK( terrain.CeilingAbove( eCoord( 5, 5 ), 3, index ) == doctest::Approx( 6 ) );
        CHECK( terrain.CeilingAbove( eCoord( 30, 5 ), 0, index ) >= 1E+19 );
        CHECK( index == -1 );
        // following an underside: the closest one within the tolerance
        CHECK( terrain.CeilingNear( eCoord( 5, 5 ), 3.1, .3 ) == 0 );
        CHECK( terrain.CeilingNear( eCoord( 11, 5 ), 3.1, .3 ) == 2 );   // onto the ramp
        CHECK( terrain.CeilingNear( eCoord( 5, 5 ), 4.5, .3 ) == -1 );
    }

    TEST_CASE("a pit takes away only the floor it was made in, and only while it is open")
    {
        eTerrain terrain;
        std::string errors;
        CHECK( terrain.AddSurfaces( "0,0,3/20,0,3/20,20,3/0,20,3", 1, errors ) == 1 );
        terrain.AddPit( eCoord( 10, 10 ), 4, 0, 5, 15, 7 );      // in the deck
        terrain.AddPit( eCoord( 50, 50 ), 4, -1, 5, 15, 7 );     // in the ground

        int index;
        terrain.SetTime( 4 );
        CHECK( terrain.Support( eCoord( 10, 10 ), 3, index ) == doctest::Approx( 3 ) );
        CHECK( terrain.PitAt( eCoord( 50, 50 ), 0 ) == -1 );

        terrain.SetTime( 10 );
        CHECK( terrain.Support( eCoord( 10, 10 ), 3, index ) == 0 );                       // through the deck to the ground
        CHECK( terrain.Support( eCoord( 15, 10 ), 3, index ) == doctest::Approx( 3 ) );    // next to the pit
        CHECK( terrain.Support( eCoord( 50, 50 ), 0, index ) < -5 );
        CHECK( terrain.PitAt( eCoord( 10, 10 ), 3 ) == 0 );
        CHECK( terrain.PitAt( eCoord( 10, 10 ), 0 ) == -1 );
        CHECK( terrain.PitAt( eCoord( 50, 50 ), 0 ) == 1 );
        CHECK( terrain.CeilingNear( eCoord( 10, 10 ), 3, .3 ) == -1 );

        terrain.SetTime( 16 );
        CHECK( terrain.Support( eCoord( 10, 10 ), 3, index ) == doctest::Approx( 3 ) );
        CHECK( terrain.Support( eCoord( 50, 50 ), 0, index ) == 0 );

        CHECK( !terrain.IsFlat() );
        terrain.Clear();
        CHECK( terrain.PitCount() == 0 );
        CHECK( terrain.IsFlat() );
    }
}
