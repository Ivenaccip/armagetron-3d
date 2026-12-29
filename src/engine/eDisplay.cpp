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

//void se_FetchAndStoreSDLInput();

#include "rSDL.h"

#include "tConfiguration.h"

// floor mirror
#ifndef DEDICATED
static REAL sr_floorMirror_strength=.1;
static tSettingItem<REAL> f_m("FLOOR_MIRROR_INT",sr_floorMirror_strength);

#include "tEventQueue.h"
#include "uInputQueue.h"
#include "eTess2.h"
#include "rTexture.h"
#include "eGameObject.h"
#include "rFont.h"
#include "eTimer.h"
#include "eCamera.h"
#include "eSensor.h"
#include "rScreen.h"
#include "rRender.h"
#include "eWall.h"
#include "eAdvWall.h"
#include "eFloor.h"
#include "rDisplayList.h"
#include "ePath.h"
#include "eGrid.h"
#include "eDebugLine.h"
#include "tDirectories.h"
#include "eRectangle.h"
#include "eTerrain.h"
#include <cmath>
#include "eFloor.h"
#include "tSysTime.h"
#include <map>

#define eWall_h 4
#define view_h 2.7

#ifdef DEBUG
bool debug_grid=0;
#endif

REAL se_upperSkyHeight=100;
REAL se_lowerSkyHeight=50;

static tSettingItem<REAL> sec_upperSkyHeight("UPPER_SKY_HEIGHT",se_upperSkyHeight);
static tSettingItem<REAL> sec_lowerSkyHeight("LOWER_SKY_HEIGHT",se_lowerSkyHeight);

#ifndef DEDICATED

void se_SurfaceColor3D( REAL height, REAL & r, REAL & g, REAL & b )
{
    eTerrain::HeightColor( height, r, g, b );
    if ( se_focus3D )
    {
        // grey, lighter the higher it is
        REAL const light = .5 + .28 * std::min( REAL( 1 ), std::max( REAL( 0 ), height / 7 ) );
        r = light * .86;
        g = light * .95;
        b = light * 1.12;
    }
}

// 3D fork: color of a surface by its height: blue low, amber middle, coral high
static void se_TerrainColor( REAL height, GLfloat & r, GLfloat & g, GLfloat & b )
{
    REAL rr, gg, bb;
    se_SurfaceColor3D( height, rr, gg, bb );
    r = rr; g = gg; b = bb;
}

// how strongly the grids on raised surfaces are drawn
static GLfloat se_GridAlpha3D()
{
    return se_focus3D ? .06f : .35f;
}

// the calm view: what is far away melts into the horizon
static GLfloat const se_focusHorizon[4] = { .05f, .06f, .078f, 1 };

static void se_FocusFog( bool on )
{
    if ( !on || !se_focus3D )
    {
        glDisable( GL_FOG );
        return;
    }
    glFogi( GL_FOG_MODE, GL_LINEAR );
    glFogf( GL_FOG_START, 45 );
    glFogf( GL_FOG_END, 210 );
    glFogfv( GL_FOG_COLOR, se_focusHorizon );
    glEnable( GL_FOG );
}

// the calm view: ground in one color, by clearing the viewport to it; that costs next to nothing
static void se_ClearFocusGround()
{
    GLint port[4];
    glGetIntegerv( GL_VIEWPORT, port );
    glScissor( port[0], port[1], port[2], port[3] );
    glEnable( GL_SCISSOR_TEST );
    glClearColor( .043f, .051f, .066f, 1 );
    glClear( GL_COLOR_BUFFER_BIT );
    glClearColor( 0, 0, 0, 1 );
    glDisable( GL_SCISSOR_TEST );
}

// the calm view: a plain sky. Comes after the solid parts of the city, so only what they leave
// open gets drawn
static void se_RenderFocusSky( eCoord const & center )
{
    int const sides = 24;
    REAL const radius = 260;
    GLfloat const high[3] = { .02f, .024f, .034f };

    glDisable( GL_TEXTURE_2D );
    glDisable( GL_CULL_FACE );
    glEnable( GL_DEPTH_TEST );
    glDepthMask( GL_FALSE );
    for ( int band = 0; band < 2; ++band )
    {
        glBegin( GL_TRIANGLE_STRIP );
        for ( int i = 0; i <= sides; ++i )
        {
            REAL const angle = i * 2 * M_PI / sides;
            eCoord const p = center + eCoord( cos( angle ), sin( angle ) ) * radius, q = band ? center : p;
            glColor3fv( band ? high : se_focusHorizon );
            glVertex3f( p.x, p.y, band ? 170 : 0 );
            glColor3fv( high );
            glVertex3f( q.x, q.y, band ? 200 : 170 );
        }
        glEnd();
    }
    glDepthMask( GL_TRUE );
    glEnable( GL_CULL_FACE );
    glEnable( GL_TEXTURE_2D );
}

// 3D fork: how strongly the floor is drawn on arenas with raised surfaces,
// so the platforms stand out against it (1: as on flat arenas)
static REAL se_floorAlpha3D = .45;
static tConfItem<REAL> se_floorAlpha3DConf( "FLOOR_ALPHA_3D", se_floorAlpha3D );

static REAL se_FloorAlpha3D()
{
    if ( eTerrain::Current().SurfaceCount() == 0 )
    {
        return se_focus3D ? .4 : 1;
    }
    return se_focus3D ? se_floorAlpha3D * .2 : se_floorAlpha3D;
}

// 3D fork: platforms are drawn solid (dark, with a grid and bright borders), so the
// ones in front hide what is behind and below them, like real floors; see-through
// platforms show every floor at once, which gets hard to read
static bool se_terrainSolid3D = true;
static tConfItem<bool> se_terrainSolid3DConf( "TERRAIN_SOLID_3D", se_terrainSolid3D );

// 3D fork: platforms you are under fade away, so they don't hide what is around you
static bool se_terrainFadeUnder = true;
static tConfItem<bool> se_terrainFadeUnderConf( "TERRAIN_FADE_UNDER", se_terrainFadeUnder );

// how much each surface is faded for a camera (0: normal, 1: faded), eased over time
struct eTerrainFade
{
    std::vector< REAL > fade;
    double lastTime = -1;
};

// is p under surface s (with some head room, so driving on top of it does not count)?
static bool se_UnderSurface( eTerrainSurface const & s, eCoord const & p, REAL z )
{
    return s.Contains( p ) && z + .5 < s.PlaneHeight( p );
}

// 3D fork: which edges of a surface continue into another surface at the same
// height (inside a hill made of several pieces)? Computed once per terrain.
static std::vector< char > const & se_SharedEdges( eTerrain const & terrain, int surface )
{
    static std::vector< std::vector< char > > shared;
    static int revision = -1;
    if ( revision != terrain.Revision() || static_cast< int >( shared.size() ) != terrain.SurfaceCount() )
    {
        revision = terrain.Revision();
        int count = terrain.SurfaceCount();
        shared.assign( count, std::vector< char >() );
        for ( int i = 0; i < count; ++i )
        {
            eTerrainSurface const & s = terrain.Surface( i );
            std::vector< eCoord > const & polygon = s.Polygon();
            shared[i].assign( polygon.size(), 0 );
            for ( size_t j = 0; j < polygon.size(); ++j )
            {
                eCoord middle = ( polygon[j] + polygon[ ( j + 1 ) % polygon.size() ] ) * .5;
                for ( int k = 0; k < count && !shared[i][j]; ++k )
                {
                    eTerrainSurface const & other = terrain.Surface( k );
                    if ( k == i || std::fabs( other.PlaneHeight( middle ) - s.PlaneHeight( middle ) ) > .01 )
                    {
                        continue;
                    }
                    // is the middle of the edge on one of the other surface's edges?
                    std::vector< eCoord > const & op = other.Polygon();
                    for ( size_t m = 0; m < op.size(); ++m )
                    {
                        eCoord a = op[m];
                        eCoord e = op[ ( m + 1 ) % op.size() ] - a;
                        REAL len2 = e.NormSquared();
                        REAL t = len2 > 0 ? eCoord::F( e, middle - a ) / len2 : 0;
                        if ( t < 0 || t > 1 )
                        {
                            continue;
                        }
                        if ( ( middle - ( a + e * t ) ).NormSquared() < 1E-4 )
                        {
                            shared[i][j] = 1;
                            break;
                        }
                    }
                }
            }
        }
    }
    static std::vector< char > none;
    if ( surface < 0 || surface >= static_cast< int >( shared.size() ) )
    {
        return none;
    }
    return shared[ surface ];
}

// 3D fork: is the camera down in a valley, below the level of the ground?
// Then the floor plane at z = 0 is above it and must not be drawn.
static bool se_CameraInValley( eCamera const * cam )
{
    eTerrain const & terrain = eTerrain::Current();
    return cam && terrain.HasValleys() && cam->CameraZ() < -.05;
}

// 3D fork: grid lines across a convex surface, on its plane, so you feel the speed in valleys
static void se_RenderSurfaceGrid( eTerrainSurface const & surface, REAL spacing, REAL lift = .02f )
{
    std::vector< eCoord > const & polygon = surface.Polygon();
    size_t n = polygon.size();
    if ( n < 3 || spacing <= 0 )
    {
        return;
    }

    // bounding box
    eCoord low = polygon[0], high = polygon[0];
    for ( auto const & p: polygon )
    {
        low.x = std::min( low.x, p.x ); low.y = std::min( low.y, p.y );
        high.x = std::max( high.x, p.x ); high.y = std::max( high.y, p.y );
    }

    glBegin( GL_LINES );
    for ( int axis = 0; axis < 2; ++axis )
    {
        REAL from = axis == 0 ? low.x : low.y;
        REAL to   = axis == 0 ? high.x : high.y;
        for ( int k = static_cast< int >( ceil( from / spacing ) ); k * spacing <= to; ++k )
        {
            REAL c = k * spacing;

            // where does the line (x = c or y = c) cut the polygon?
            REAL lo = 1E+20, hi = -1E+20;
            for ( size_t i = 0, j = n - 1; i < n; j = i++ )
            {
                eCoord const & a = polygon[j];
                eCoord const & b = polygon[i];
                REAL ca = axis == 0 ? a.x : a.y, cb = axis == 0 ? b.x : b.y;
                if ( ( ca - c ) * ( cb - c ) > 0 || ca == cb )
                {
                    continue;
                }
                REAL t = ( c - ca ) / ( cb - ca );
                REAL other = axis == 0 ? a.y + t * ( b.y - a.y ) : a.x + t * ( b.x - a.x );
                lo = std::min( lo, other );
                hi = std::max( hi, other );
            }
            if ( hi <= lo )
            {
                continue;
            }
            eCoord p1 = axis == 0 ? eCoord( c, lo ) : eCoord( lo, c );
            eCoord p2 = axis == 0 ? eCoord( c, hi ) : eCoord( hi, c );
            glVertex3f( p1.x, p1.y, surface.PlaneHeight( p1 ) + lift );
            glVertex3f( p2.x, p2.y, surface.PlaneHeight( p2 ) + lift );
        }
    }
    glEnd();
}

// 3D fork: draws the valleys as solid ground with a grid, below the level of the floor.
// They are solid, so they hide what is below them and write depth like real ground.
static void se_RenderValleys( eTerrain const & terrain )
{
    if ( !terrain.HasValleys() )
    {
        return;
    }

    GLboolean depthTest = glIsEnabled( GL_DEPTH_TEST );
    glEnable( GL_DEPTH_TEST );
    glDepthMask( GL_TRUE );
    glDisable( GL_BLEND );

    for ( int i = 0; i < terrain.SurfaceCount(); ++i )
    {
        eTerrainSurface const & surface = terrain.Surface( i );
        std::vector< eCoord > const & polygon = surface.Polygon();
        if ( !surface.Sunken() || polygon.size() < 3 )
        {
            continue;
        }

        REAL height = 0;
        for ( auto const & p: polygon )
        {
            height += surface.PlaneHeight( p );
        }
        height /= polygon.size();
        GLfloat cr, cg, cb;
        se_TerrainColor( height, cr, cg, cb );

        // the ground of the valley: dark, tinted by its depth
        glColor4f( cr * .16f, cg * .16f, cb * .16f, 1 );
        glBegin( GL_TRIANGLE_FAN );
        for ( auto const & p: polygon )
        {
            glVertex3f( p.x, p.y, surface.PlaneHeight( p ) );
        }
        glEnd();
    }

    // grid lines and borders on top, translucent
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    glDepthMask( GL_FALSE );
    REAL spacing = se_GridSize();
    for ( int i = 0; i < terrain.SurfaceCount(); ++i )
    {
        eTerrainSurface const & surface = terrain.Surface( i );
        std::vector< eCoord > const & polygon = surface.Polygon();
        if ( !surface.Sunken() || polygon.size() < 3 )
        {
            continue;
        }

        REAL height = 0;
        for ( auto const & p: polygon )
        {
            height += surface.PlaneHeight( p );
        }
        height /= polygon.size();
        GLfloat cr, cg, cb;
        se_TerrainColor( height, cr, cg, cb );

        glLineWidth( 1 );
        glColor4f( cr, cg, cb, se_GridAlpha3D() );
        se_RenderSurfaceGrid( surface, spacing );

        glLineWidth( 2 );
        glColor4f( .5f + .5f * cr, .5f + .5f * cg, .5f + .5f * cb, .8f );
        glBegin( GL_LINE_LOOP );
        for ( auto const & p: polygon )
        {
            glVertex3f( p.x, p.y, surface.PlaneHeight( p ) + .02f );
        }
        glEnd();
    }
    glLineWidth( 1 );

    if ( !depthTest )
    {
        glDisable( GL_DEPTH_TEST );
    }
}

// 3D fork: seconds a trap blinks before it opens
static const REAL se_trapWarning3D = 2;

// 3D fork: holes in the ground. Closed: a marked panel; the last seconds before
// opening it blinks; open: a black pit with walls fading into the void.
static void se_RenderHoles( eTerrain const & terrain, REAL now )
{
    if ( !terrain.HasTraps() )
    {
        return;
    }

    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    glDepthMask( GL_FALSE );

    for ( int i = 0; i < terrain.SurfaceCount(); ++i )
    {
        eTerrainSurface const & surface = terrain.Surface( i );
        std::vector< eCoord > const & polygon = surface.Polygon();
        if ( !surface.IsHole() || polygon.size() < 3 )
        {
            continue;
        }

        if ( surface.OpenAt( now ) )
        {
            // the pit: black, so falling cycles drawn later still show inside it
            // (colors go inside of glBegin, or gl4es, which joins primitives, loses them)
            glBegin( GL_TRIANGLE_FAN );
            glColor4f( 0, 0, 0, 1 );
            for ( auto const & p: polygon )
            {
                glVertex3f( p.x, p.y, .01f );
            }
            glEnd();

            // walls going down into the dark
            glBegin( GL_QUADS );
            for ( size_t j = 0; j < polygon.size(); ++j )
            {
                eCoord const & p = polygon[j];
                eCoord const & q = polygon[ ( j + 1 ) % polygon.size() ];
                glColor4f( .9f, .2f, .1f, .5f );
                glVertex3f( p.x, p.y, 0 );
                glVertex3f( q.x, q.y, 0 );
                glColor4f( 0, 0, 0, 0 );
                glVertex3f( q.x, q.y, -10 );
                glVertex3f( p.x, p.y, -10 );
            }
            glEnd();

            glLineWidth( 3 );
            glBegin( GL_LINE_LOOP );
            glColor4f( 1, .25f, .15f, 1 );
        }
        else
        {
            bool warn = surface.TimeToOpen( now ) < se_trapWarning3D;
            bool on = warn && fmod( now * 4, 1 ) < .5;
            glBegin( GL_TRIANGLE_FAN );
            glColor4f( 1, .3f, .15f, on ? .45f : .08f );
            for ( auto const & p: polygon )
            {
                glVertex3f( p.x, p.y, .01f );
            }
            glEnd();
            glLineWidth( on ? 3 : 1.5f );
            glBegin( GL_LINE_LOOP );
            glColor4f( 1, .35f, .2f, on ? 1 : .55f );
        }

        for ( auto const & p: polygon )
        {
            glVertex3f( p.x, p.y, .02f );
        }
        glEnd();
    }
    glLineWidth( 1 );
}

// draws the raised surfaces of the arena as translucent decks

// 3D fork: special pieces of track (eTerrainZone). Colors stay away from the team
// colors (blue, red), the floors (white, amber, green) and the traps (red):
// boosts cyan, launch pads yellow, gravity pads violet.
static void se_ZoneFrame( eTerrainZone const & zone, eCoord & along, eCoord & across,
                          REAL & a0, REAL & a1, REAL & c0, REAL & c1 )
{
    along = zone.dir.NormSquared() > 0 ? zone.dir : eCoord( 0, 1 );
    across = along.Turn( 0, 1 );
    a0 = c0 = 1E+20;
    a1 = c1 = -1E+20;
    for ( auto const & c: zone.area.Polygon() )
    {
        REAL a = eCoord::F( c, along ), b = eCoord::F( c, across );
        a0 = a < a0 ? a : a0; a1 = a > a1 ? a : a1;
        c0 = b < c0 ? b : c0; c1 = b > c1 ? b : c1;
    }
}

static void se_ZoneVertex( eTerrainZone const & zone, eCoord const & along, eCoord const & across, REAL a, REAL c, REAL lift )
{
    eCoord p = along * a + across * c;
    glVertex3f( p.x, p.y, zone.area.PlaneHeight( p ) + lift );
}

static void se_ZoneOutline( eTerrainZone const & zone, REAL z, bool atPlane )
{
    glBegin( GL_LINE_LOOP );
    for ( auto const & c: zone.area.Polygon() )
    {
        glVertex3f( c.x, c.y, atPlane ? zone.area.PlaneHeight( c ) + z : z );
    }
    glEnd();
}

static void se_ZoneFill( eTerrainZone const & zone, REAL z, bool atPlane )
{
    glBegin( GL_POLYGON );
    for ( auto const & c: zone.area.Polygon() )
    {
        glVertex3f( c.x, c.y, atPlane ? zone.area.PlaneHeight( c ) + z : z );
    }
    glEnd();
}

static void se_RenderZones3D( eCamera const * cam )
{
    eTerrain const & terrain = eTerrain::Current();
    if ( terrain.ZoneCount() == 0 )
    {
        return;
    }
    REAL t = se_GameTime();
    REAL const pi = 3.14159265f;

    // leave the state as it was for whatever is drawn next
    glPushAttrib( GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_LINE_BIT | GL_CURRENT_BIT );
    glDisable( GL_TEXTURE_2D );
    glDisable( GL_LIGHTING );
    glDisable( GL_CULL_FACE );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    glDepthMask( GL_FALSE );

    for ( int i = 0; i < terrain.ZoneCount(); ++i )
    {
        eTerrainZone const & zone = terrain.Zone( i );
        eCoord along, across;
        REAL a0, a1, c0, c1;
        se_ZoneFrame( zone, along, across, a0, a1, c0, c1 );
        REAL len = a1 - a0, wid = c1 - c0, mid = ( c0 + c1 ) / 2;

        if ( zone.kind == eTerrainZone::Boost )
        {
            bool on = zone.OnAt( t );
            // blinks the last second before it switches off
            bool warn = on && zone.TimeToSwitch( t ) < 1 && fmod( t * 6, 1 ) < .5;
            REAL k = on ? ( warn ? .45 : 1 ) : .3;
            glColor4f( .3f, 1, 1, .2f * k );
            se_ZoneFill( zone, .03, true );
            glLineWidth( 2.5 );
            glColor4f( .4f, 1, 1, .9f * k );
            se_ZoneOutline( zone, .05, true );
            glLineWidth( 1 );

            // chevrons pointing along; they run while the strip is on
            REAL step = wid * .8;
            REAL shift = on ? fmod( t * 14, step ) : step * .5;
            REAL h = wid * .32, th = wid * .14;
            glBegin( GL_QUADS );
            for ( REAL s = a0 + shift; s + h * .8 + th < a1; s += step )
            {
                REAL fade = on ? .4 + .6 * ( s - a0 ) / len : 1;
                glColor4f( .45f, 1, 1, .9f * k * fade );
                se_ZoneVertex( zone, along, across, s, mid - h, .06 );
                se_ZoneVertex( zone, along, across, s + th, mid - h, .06 );
                se_ZoneVertex( zone, along, across, s + th + h * .8, mid, .06 );
                se_ZoneVertex( zone, along, across, s + h * .8, mid, .06 );
                se_ZoneVertex( zone, along, across, s + h * .8, mid, .06 );
                se_ZoneVertex( zone, along, across, s + th + h * .8, mid, .06 );
                se_ZoneVertex( zone, along, across, s + th, mid + h, .06 );
                se_ZoneVertex( zone, along, across, s, mid + h, .06 );
            }
            glEnd();
        }
        else if ( zone.kind == eTerrainZone::Launch )
        {
            REAL pulse = .5 + .5 * sin( t * 5 );
            glColor4f( 1, .92f, .35f, .18f + .1f * pulse );
            se_ZoneFill( zone, .03, true );
            glLineWidth( 3 );
            glColor4f( 1, .95f, .4f, .95f );
            se_ZoneOutline( zone, .05, true );
            glLineWidth( 1 );

            // three big chevrons, lighting up one after the other
            REAL h = wid * .36, th = wid * .12;
            glBegin( GL_QUADS );
            for ( int n = 0; n < 3; ++n )
            {
                REAL s = a0 + len * ( .12 + .26 * n );
                REAL glow = fmod( t * 2.5 - n * .33 + 3, 1 );
                glColor4f( 1, .95f, .45f, .35f + .6f * ( glow < .5 ? 1 - glow * 2 : 0 ) );
                se_ZoneVertex( zone, along, across, s, mid - h, .06 );
                se_ZoneVertex( zone, along, across, s + th, mid - h, .06 );
                se_ZoneVertex( zone, along, across, s + th + h * .7, mid, .06 );
                se_ZoneVertex( zone, along, across, s + h * .7, mid, .06 );
                se_ZoneVertex( zone, along, across, s + h * .7, mid, .06 );
                se_ZoneVertex( zone, along, across, s + th + h * .7, mid, .06 );
                se_ZoneVertex( zone, along, across, s + th, mid + h, .06 );
                se_ZoneVertex( zone, along, across, s, mid + h, .06 );
            }
            glEnd();

            // where the throw goes, for a cycle at the base speed: a dashed arc from where
            // the cycles take off (the edge they drive in over) to a ring where they land
            eCoord start = zone.Middle();
            REAL aMid = eCoord::F( start, along );
            REAL z0 = zone.area.PlaneHeight( start );
            REAL total = aMid - a0 + zone.distance;
            REAL tf = total / 20;
            tf = tf < .4 ? .4 : ( tf > 2.5 ? 2.5 : tf );
            REAL speed = total / tf;
            REAL vz = ( zone.targetZ - z0 ) / tf + 10 * tf;
            eCoord edge = along * a0 + across * mid;
            glLineWidth( 2.5 );
            glBegin( GL_LINES );
            int const n = 40;
            for ( int j = 0; j < n; ++j )
            {
                if ( ( j + static_cast< int >( t * 8 ) ) % 3 == 2 )
                {
                    continue;
                }
                for ( int e = 0; e < 2; ++e )
                {
                    REAL u = ( j + e ) / REAL( n );
                    REAL tt = tf * u;
                    eCoord p = edge + along * ( speed * tt );
                    glColor4f( 1, .95f, .45f, .3f + .5f * ( 1 - u * .5f ) );
                    glVertex3f( p.x, p.y, z0 + vz * tt - 10 * tt * tt + .1 );
                }
            }
            glEnd();
            eCoord land = along * ( aMid + zone.distance ) + across * mid;
            REAL r = wid * .35;
            glColor4f( 1, .95f, .45f, .85f );
            glBegin( GL_LINE_LOOP );
            for ( int j = 0; j < 24; ++j )
            {
                REAL q = 2 * pi * j / 24;
                glVertex3f( land.x + r * cos( q ), land.y + r * sin( q ), zone.targetZ + .06 );
            }
            glEnd();
            glLineWidth( 1 );
        }
        else if ( zone.kind == eTerrainZone::Invert )
        {
            REAL pulse = .5 + .5 * sin( t * 3 );
            eCoord m = zone.Middle();
            REAL z0 = zone.area.PlaneHeight( m );
            int index;
            REAL ceiling = terrain.CeilingAbove( m, z0 + .5, index );
            bool roof = index >= 0 && ceiling < z0 + 10;

            glColor4f( .75f, .5f, 1, .22f + .12f * pulse );
            se_ZoneFill( zone, .03, true );
            glLineWidth( 3 );
            glColor4f( .82f, .6f, 1, .95f );
            se_ZoneOutline( zone, .05, true );
            if ( roof )
            {
                // the same outline under the deck, where the cycles end up
                glColor4f( .82f, .6f, 1, .5f + .4f * pulse );
                se_ZoneOutline( zone, ceiling - .04, false );
                glColor4f( .75f, .5f, 1, .12f );
                se_ZoneFill( zone, ceiling - .05, false );
            }
            glLineWidth( 1 );

            // chevrons pointing in under the deck: the way that works
            if ( zone.dir.NormSquared() > 0 )
            {
                REAL h = wid * .3, th = wid * .1;
                glBegin( GL_QUADS );
                for ( int n = 0; n < 2; ++n )
                {
                    REAL s = a0 + len * ( .22 + .34 * n );
                    REAL glow = fmod( t * 1.5 - n * .5 + 3, 1 );
                    glColor4f( .85f, .65f, 1, .4f + .55f * ( glow < .5 ? 1 - glow * 2 : 0 ) );
                    se_ZoneVertex( zone, along, across, s, mid - h, .06 );
                    se_ZoneVertex( zone, along, across, s + th, mid - h, .06 );
                    se_ZoneVertex( zone, along, across, s + th + h * .7, mid, .06 );
                    se_ZoneVertex( zone, along, across, s + h * .7, mid, .06 );
                    se_ZoneVertex( zone, along, across, s + h * .7, mid, .06 );
                    se_ZoneVertex( zone, along, across, s + th + h * .7, mid, .06 );
                    se_ZoneVertex( zone, along, across, s + th, mid + h, .06 );
                    se_ZoneVertex( zone, along, across, s, mid + h, .06 );
                }
                glEnd();
            }

            // streaks rising from the pad to the deck
            REAL top = roof ? ceiling : z0 + 3;
            glLineWidth( 2 );
            glBegin( GL_LINES );
            for ( int j = 0; j < 16; ++j )
            {
                REAL u = a0 + len * ( .1 + .8 * fmod( j * .618f, 1 ) );
                REAL v = c0 + wid * ( .1 + .8 * fmod( j * .377f + .2f, 1 ) );
                REAL f = fmod( t * 1.2 + j * .29f, 1 );
                REAL zz = z0 + ( top - z0 ) * f;
                eCoord p = along * u + across * v;
                glColor4f( .85f, .65f, 1, .8f * ( 1 - f * .7f ) );
                glVertex3f( p.x, p.y, zz );
                glVertex3f( p.x, p.y, zz + ( top - z0 ) * .18 );
            }
            glEnd();
            glLineWidth( 1 );

        }
    }

    glPopAttrib();
}

// 3D fork: pieces of floor that a power took away: black with orange rings around the edge.
// Before it opens, the rings close in on it; before it closes, it blinks.
static void se_RenderPits()
{
    eTerrain const & terrain = eTerrain::Current();
    REAL now = se_GameTime();
    for ( int i = 0; i < terrain.PitCount(); ++i )
    {
        eTerrainPit const & pit = terrain.Pit( i );
        REAL const shown = pit.open - .3f;
        if ( now < shown || now >= pit.close )
        {
            continue;
        }

        glPushAttrib( GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT );
        glDisable( GL_TEXTURE_2D );
        glDisable( GL_LIGHTING );
        glDisable( GL_CULL_FACE );
        glEnable( GL_BLEND );
        glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
        glDepthMask( GL_FALSE );

        int const corners = 32;
        eCoord corner[ corners ];
        for ( int j = 0; j < corners; ++j )
        {
            REAL a = j * 2 * M_PI / corners;
            corner[j] = eCoord( cos( a ), sin( a ) ) * pit.radius;
        }
        // (bands of triangles, not lines, those are thin on phones. The color goes inside of
        // glBegin: gl4es joins primitives, and one set in between is lost)
        auto ring = [&]( REAL inner, REAL outer, REAL lift, float green, float alpha )
        {
            glBegin( GL_TRIANGLES );
            glColor4f( 1, green, .05f, alpha );
            for ( int j = 0; j < corners; ++j )
            {
                eCoord const & c0 = corner[j];
                eCoord const & c1 = corner[ ( j + 1 ) % corners ];
                eCoord const p[4] = { pit.center + c0 * inner, pit.center + c0 * outer, pit.center + c1 * outer, pit.center + c1 * inner };
                for ( int v: { 0, 1, 2, 0, 2, 3 } )
                {
                    glVertex3f( p[v].x, p[v].y, pit.PlaneHeight( p[v] ) + lift );
                }
            }
            glEnd();
        };

        bool open = now >= pit.open;
        if ( open )
        {
            glBegin( GL_TRIANGLE_FAN );
            glColor4f( 0, 0, 0, 1 );
            for ( eCoord const & c: corner )
            {
                eCoord p = pit.center + c;
                glVertex3f( p.x, p.y, pit.PlaneHeight( p ) + .03f );
            }
            glEnd();
        }
        bool dim = open && pit.close - now < 1.5 && fmod( now * 5, 1 ) < .5;
        REAL wide = open ? 0 : ( pit.open - now ) * 2;
        for ( int k = 0; k < 4; ++k )
        {
            REAL const outer = 1 - k * .1f + wide;
            ring( outer - ( k == 0 ? .05f : .02f ), outer, .05f, .5f - k * .07f, ( dim ? .3f : 1 ) * ( 1 - k * .23f ) );
        }
        glPopAttrib();
    }
}

// draws the buildings of the city (gCityLook)
void (*se_cityHook3D)( eCamera const * cam ) = 0;
// draws the special pieces of track in the city; false: there is none
bool (*se_cityZonesHook3D)( eCamera const * cam ) = 0;

static void se_RenderTerrain( eCamera const * cam )
{
    eTerrain const & terrain = eTerrain::Current();
    if ( terrain.SurfaceCount() == 0 )
    {
        return;
    }

    // which surfaces are over the camera or the object it follows?
    static std::map< eCamera const *, eTerrainFade > fades;
    eTerrainFade & fade = fades[ cam ];
    if ( static_cast< int >( fade.fade.size() ) != terrain.SurfaceCount() )
    {
        fade.fade.assign( terrain.SurfaceCount(), 0 );
        fade.lastTime = -1;
    }
    double now = tSysTimeFloat();
    REAL dt = fade.lastTime < 0 ? 1 : now - fade.lastTime;
    if ( dt < 0 || dt > 1 )
    {
        dt = 1;
    }
    fade.lastTime = now;
    REAL ease = 1 - exp( -dt / .12 );
    // turned over with an upside down cycle, the deck it hangs from is the floor:
    // nothing fades, and decks seen from below are solid
    bool turned = cam && cam->Roll3D() > .5;
    REAL camZ = cam ? cam->ViewZ3D() : 0;
    for ( int i = 0; i < terrain.SurfaceCount(); ++i )
    {
        REAL target = 0;
        if ( se_terrainFadeUnder && cam && !turned )
        {
            eTerrainSurface const & surface = terrain.Surface( i );
            eGameObject const * center = cam->Center();
            if ( se_UnderSurface( surface, cam->CameraPos(), cam->CameraZ() - .5 ) ||
                 ( center && se_UnderSurface( surface, center->Position(), center->Base3D() ) ) )
            {
                target = 1;
            }
        }
        fade.fade[i] += ( target - fade.fade[i] ) * ease;
    }

    glDisable( GL_TEXTURE_2D );
    glDisable( GL_LIGHTING );
    glDisable( GL_CULL_FACE );

    // valleys are solid ground below the floor level
    se_RenderValleys( terrain );

    // holes in the ground that open from time to time
    REAL gameTime = se_GameTime();
    se_RenderHoles( terrain, gameTime );

    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );

    REAL spacing = se_GridSize();

    // solid platforms first (they write depth and hide what is behind them), then the
    // see-through ones: all of them in the classic look, or the ones faded because
    // the camera or the cycle is under them
    for ( int pass = 0; pass < 2; ++pass )
    {
    bool solidPass = pass == 0;
    if ( solidPass && !se_terrainSolid3D )
    {
        continue;
    }
    glDepthMask( solidPass ? GL_TRUE : GL_FALSE );

    for ( int i = 0; i < terrain.SurfaceCount(); ++i )
    {
        eTerrainSurface const & surface = terrain.Surface( i );
        std::vector< eCoord > const & polygon = surface.Polygon();
        if ( polygon.size() < 3 || surface.Sunken() || surface.IsHole() )
        {
            continue;
        }

        // faded surfaces are almost see-through. Solid ones are those seen from above;
        // from below (the camera lower than the platform, like from the cycle) a solid
        // underside would hide everything beyond it, so those stay see-through
        GLfloat f = fade.fade[i];
        GLfloat keep = 1 - .8f * f;
        REAL lowest = 1E+20;
        for ( auto const & p: polygon )
        {
            lowest = std::min( lowest, surface.PlaneHeight( p ) );
        }
        bool fromAbove = !cam || camZ > lowest + .2;
        bool floorSide = fromAbove || ( turned && camZ < lowest - .2 );
        bool solid = se_terrainSolid3D && f < .5f && floorSide;
        if ( solid != solidPass )
        {
            continue;
        }

        // traps: an open one is gone, only a faint outline shows where it was;
        // a closed one blinks red the last seconds before it opens
        bool warn = false;
        if ( surface.IsTrap() )
        {
            if ( surface.OpenAt( gameTime ) )
            {
                glLineWidth( 1 );
                glColor4f( 1, .25f, .2f, .35f );
                glBegin( GL_LINE_LOOP );
                for ( auto const & p: polygon )
                {
                    glVertex3f( p.x, p.y, surface.PlaneHeight( p ) );
                }
                glEnd();
                continue;
            }
            warn = surface.TimeToOpen( gameTime ) < se_trapWarning3D && fmod( gameTime * 4, 1 ) < .5;
        }

        // average height picks the color
        REAL height = 0;
        for ( auto const & p: polygon )
        {
            height += surface.PlaneHeight( p );
        }
        height /= polygon.size();
        GLfloat cr, cg, cb;
        se_TerrainColor( height, cr, cg, cb );

        // the deck itself (convex polygons are drawn correctly): solid and dark, or
        // filled in its color and see-through
        if ( solid )
        {
            glColor4f( cr * .2f, cg * .2f, cb * .2f, 1 );
        }
        else
        {
            glColor4f( cr, cg, cb, .3f * keep );
        }
        glBegin( GL_TRIANGLE_FAN );
        for ( auto const & p: polygon )
        {
            glVertex3f( p.x, p.y, surface.PlaneHeight( p ) );
        }
        glEnd();

        // sides, not where the surface continues into another one (inside hills). See-through
        // platforms get faint sides down to the ground, so they read as blocks. Solid ones
        // that float (cycles drive under them) get only a slab edge, so the space below
        // stays open and doesn't look like a wall; ramps from the ground stay wedges.
        std::vector< char > const & shared = se_SharedEdges( terrain, i );
        REAL const slab = solid && lowest > 2 ? .45 : -1;
        if ( solid )
        {
            glColor4f( cr * .12f, cg * .12f, cb * .12f, 1 );
        }
        else
        {
            glColor4f( cr, cg, cb, .12f * keep );
        }
        glBegin( GL_QUADS );
        for ( size_t j = 0; j < polygon.size(); ++j )
        {
            if ( shared[j] )
            {
                continue;
            }
            eCoord const & p = polygon[j];
            eCoord const & q = polygon[ ( j + 1 ) % polygon.size() ];
            REAL hp = surface.PlaneHeight( p ), hq = surface.PlaneHeight( q );
            glVertex3f( p.x, p.y, slab > 0 ? hp - slab : 0 );
            glVertex3f( q.x, q.y, slab > 0 ? hq - slab : 0 );
            glVertex3f( q.x, q.y, hq );
            glVertex3f( p.x, p.y, hp );
        }
        glEnd();

        // a grid on solid platforms, like the floor, so speed and position read on them
        if ( solid )
        {
            glDepthMask( GL_FALSE );
            glLineWidth( 1 );
            glColor4f( cr, cg, cb, se_GridAlpha3D() );
            // (on the underside when seen from below, turned over with an upside down cycle)
            se_RenderSurfaceGrid( surface, spacing, fromAbove ? .02f : -.02f );
            glDepthMask( GL_TRUE );
        }

        // its bright border, and posts down to the ground for depth perception
        glLineWidth( 2.5f - f );
        if ( warn )
        {
            glLineWidth( 4 );
            glColor4f( 1, .2f, .15f, 1 );
        }
        else if ( se_focus3D )
        {
            // slopes stand out
            glColor4f( cr, cg, cb, fabs( surface.A() ) + fabs( surface.B() ) > .01 ? 1 : .55f );
        }
        else
        {
            glColor4f( .5f + .5f * cr, .5f + .5f * cg, .5f + .5f * cb, 1.f - .6f * f );
        }
        glBegin( GL_LINE_LOOP );
        for ( auto const & p: polygon )
        {
            glVertex3f( p.x, p.y, surface.PlaneHeight( p ) + .02f );
        }
        glEnd();
        glLineWidth( 1 );
        glColor4f( cr, cg, cb, .5f * keep );
        glBegin( GL_LINES );
        for ( size_t j = 0; j < polygon.size(); ++j )
        {
            // posts only on the outside corners of a block
            size_t before = ( j + polygon.size() - 1 ) % polygon.size();
            if ( shared[j] || shared[before] )
            {
                continue;
            }
            eCoord const & p = polygon[j];
            glVertex3f( p.x, p.y, 0 );
            glVertex3f( p.x, p.y, surface.PlaneHeight( p ) );
        }
        glEnd();
    }
    }

    glDepthMask( GL_TRUE );
    glEnable( GL_CULL_FACE );
}

// select the lower sky
static rFileTexture & se_Sky()
{
    static char const * skyPath="textures/sky.png";
    static char const * skyPathMoviepack="moviepack/sky.png";
    static rFileTexture sky(rTextureGroups::TEX_FLOOR,skyPath,1,1,true);
    static rFileTexture sky_moviepack(rTextureGroups::TEX_FLOOR,skyPathMoviepack,1,1,true);

    if (se_MoviePack())
    {
        // Since old movie packs usually don't include sky.png we need to
        // be nice and fall back to the default sky tecture. -k
        tString s = tDirectories::Data().GetReadPath( skyPathMoviepack );
        if(strlen(s) > 0)
            return sky_moviepack;
    }

    return sky;
}

static void se_SelectSky()
{
    static rFileTexture & sky = se_Sky();
    sky.Select();
}

static REAL se_upperSkyScale=1;
static REAL se_upperSkyColorR=.5;
static REAL se_upperSkyColorG=.5;
static REAL se_upperSkyColorB=1;
static tSettingItem<REAL> sec_upperSkyScale("UPPER_SKY_SCALE",se_upperSkyScale);
static tSettingItem<REAL> sec_upperSkyColorR("UPPER_SKY_RED",se_upperSkyColorR);
static tSettingItem<REAL> sec_upperSkyColorG("UPPER_SKY_GREEN",se_upperSkyColorG);
static tSettingItem<REAL> sec_upperSkyColorB("UPPER_SKY_BLUE",se_upperSkyColorB);

// select the upper sky
static rFileTexture * se_UpperSky()
{
    static char const * skyPath="textures/upper_sky.png";
    static char const * skyPathMoviepack="moviepack/upper_sky.png";
    static rFileTexture sky(rTextureGroups::TEX_FLOOR,skyPath,1,1,true);
    static rFileTexture sky_moviepack(rTextureGroups::TEX_FLOOR,skyPathMoviepack,1,1,true);

    if (se_MoviePack())
    {
        tString s = tDirectories::Data().GetReadPath( skyPathMoviepack );
        if(s.Len() > 1)
            return &sky_moviepack;
    }

    if( tDirectories::Data().GetReadPath( skyPath ).Len() > 1 ){
        return &sky;
    }

    return NULL;
}

static void se_SelectUpperSky()
{
    static rFileTexture * sky = se_UpperSky();
    if( sky )
    {
        sky->Select();
    }
    else
    {
        se_glFloorTexture();
    }
}

// if the rip bug is activated, don't use the rim to draw the floor
extern short se_bugRip;

// passes a vertex with z-projected texture coordinates to OpenGL
static inline void TexVertex( REAL x, REAL y, REAL h)
{
    glTexCoord2f(x, y);
    glVertex3f  (x, y, h);
}

// renders a finite rectangle
static void finite_xy_plane( const eCoord &pos,const eCoord &dir,REAL h, eRectangle rect )
{
    // expand plane to camera position to avoid embarrasing reflection bug
    if ( sr_floorMirror )
        rect.Include( pos );

    // fetch rectangle coordinates
    REAL lx = rect.GetLow().x;
    REAL ly = rect.GetLow().y;
    REAL hx = rect.GetHigh().x;
    REAL hy = rect.GetHigh().y;

    // draw rectangle as triangle fan (good for avoiding artefacts near pos)
    BeginTriangleFan();
    TexVertex( pos.x-dir.x, pos.y-dir.y, h );
    TexVertex(lx, ly, h);
    TexVertex(lx, hy, h);
    TexVertex(hx, hy, h);
    TexVertex(hx, ly, h);
    TexVertex(lx, ly, h);
    RenderEnd();
}

static void infinity_xy_plane(eCoord const & pos, const eCoord &dir,REAL h=0){
    bool use_rim=false;
    REAL zero=0;

    if (sr_highRim)
        use_rim=true;

    if ( se_bugRip )
        use_rim=false;

    // always use the rim if infinity rendering is turned off
    use_rim |= !sr_infinityPlane;

    if (use_rim){
        /*
          // the rim wall based rendering does not work properly for shaped arenas, so
          // it's been replaced.

                BeginTriangles();
                for(int i=se_rimWalls.Len()-1;i>=0;i--){
                    eCoord p1=se_rimWalls(i)->EndPoint(0);
                    eCoord p2=se_rimWalls(i)->EndPoint(1);

                    glTexCoord2f(pos.x, pos.y);
                    glVertex3f  (pos.x, pos.y, h);

                    glTexCoord2f(p1.x, p1.y);
                    glVertex3f  (p1.x, p1.y, h);

                    glTexCoord2f(p2.x, p2.y);
                    glVertex3f  (p2.x, p2.y, h);
                }
                RenderEnd();
        */
        finite_xy_plane( pos, dir, h, eWallRim::GetBounds() );
    }
    else
    {
        if (!sr_infinityPlane)
            zero=.001;

        BeginTriangleFan();

        glTexCoord4f(pos.x-dir.x, pos.y-dir.y, h, 1);
        glVertex4f  (pos.x-dir.x, pos.y-dir.y, h, 1);

        glTexCoord4f(1,0.1,zero*h,zero);
        glVertex4f  (1,0.1,zero*h,zero);

        glTexCoord4f(0.1,1.1,zero*h,zero);
        glVertex4f  (0.1,1.1,zero*h,zero);

        glTexCoord4f(-1,0.1,zero*h,zero);
        glVertex4f  (-1,0.1,zero*h,zero);


        glTexCoord4f(0.1,-1.1,zero*h,zero);
        glVertex4f  (0.1,-1.1,zero*h,zero);

        glTexCoord4f(1,0.1,zero*h,zero);
        glVertex4f  (1,0.1,zero*h,zero);

        RenderEnd();
    }
}

static REAL z=0;

/* Try to get ride of these functions as it seems useless to use them instead of the cam parameter itself
int           eGrid::NumberOfCameras(){return cameras.Len();}
const eCoord& eGrid::CameraPos(int i){return cameras(i)->CameraPos();}
eCoord eGrid::CameraGlancePos(int i){return cameras(i)->CameraGlancePos();}
const eCoord& eGrid::CameraDir(int i){return cameras(i)->CameraDir();}
REAL          eGrid::CameraHeight(int i){return cameras(i)->CameraZ();}
*/



class eZNearSensor: public eSensor
{
public:
    static bool AdaptZNear( REAL & zNear, eWall const * wall, eCamera const * camera )
    {
        REAL len = wall->Len();
        if ( len > .01)
        {
            REAL zDist = ::z - wall->Height();
            if ( zDist < zNear )
            {
                const eCoord& camPos = camera->CameraPos();
                const eCoord& camDir = camera->CameraDir();
                eCoord base = wall->EndPoint(0);
                eCoord end = wall->EndPoint(1);
                
                if ( eCoord::F( base-camPos, camDir ) > 0.01f || eCoord::F( end-camPos, camDir ) > 0.01f )
                {
                    eCoord dirNorm = end - base;
                    dirNorm.Normalize();
                    eCoord camRelative = ( camPos - base ).Turn( dirNorm.Conj() );
                    REAL dist = fabs( camRelative.y );
                    if ( camRelative.x < 0 )
                    {
                        dist -= camRelative.x;
                    }
                    if ( camRelative.x > len )
                    {
                        dist += camRelative.x - len;
                    }
                    if ( dist < zDist )
                    {
                        dist = zDist;
                    }
                    // TODO: better criterion for ingoring of walls
                    if ( dist < zNear && dist > 0.001f )
                    {
                        zNear = dist;
                        return true;
                    }
                }
            }
        }

        return false;
    }

    eZNearSensor(eGameObject *o,const eCoord &start,const eCoord &d, REAL & zNear, eCamera const * camera )
    :eSensor( o, start, d ), zNear_( zNear ), camera_( camera )
    {}

    void Detect()
    {
        detect( zNear_ * 2 );
    }

    // called when passing an edge
    ePassEdgeResult PassEdge( const eWall * w, REAL time, REAL, int) override
    {
        // adapt zNear and be done
        if( AdaptZNear( zNear_, w, camera_ ) )
        {
            return eAbort;
        }

        return eContinue;
    }
private:
    REAL & zNear_; // the reference to the near clipping plane value
    eCamera const * camera_; // the camera currently in use
};

void paint_sr_lowerSky(eGrid *grid, int viewer,bool sr_upperSky, eCamera* cam ){
    TexMatrix();
    glLoadIdentity();
    glScalef(.005,.005,.005);
    glEnable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);

    if (sr_skyWobble){
        glTranslatef(se_GameTime()*.1,se_GameTime()*.07145,0);
        glScalef(1+.2*sin(se_GameTime()),1+.1*cos(se_GameTime()),1);
        glTranslatef(-300,-200,0);
    }

    se_SelectSky();

    REAL sa=(se_lowerSkyHeight-z)*.1;
    if (sa>1) sa=1;
    if (!sr_upperSky){
        sa=1;
        glBlendFunc(GL_SRC_ALPHA,GL_ZERO);
    }
    if (sa>0){
        glColor4f(1,1,1,sa);
        infinity_xy_plane(cam->CameraPos(),cam->CameraDir(),se_lowerSkyHeight);
    }
    if (!sr_upperSky && sr_alphaBlend)
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
}

void eGrid::display_simple( eCamera* cam, int viewer,bool floor,
                            bool sr_upperSky,bool sr_lowerSky,
                            REAL flooralpha,
                            bool eWalls,bool gameObjects,
                            REAL& zNear){
    sr_CheckGLError();

    /*
    static GLfloat S[]={1,0,0,0};
    static GLfloat T[]={0,1,0,0};
    static GLfloat R[]={0,0,1,0};
    static GLfloat Q[]={0,0,0,1};

    glTexGeni(GL_S,GL_TEXTURE_GEN_MODE,GL_OBJECT_LINEAR);
    glTexGenfv(GL_S,GL_OBJECT_PLANE,S);

    glTexGeni(GL_T,GL_TEXTURE_GEN_MODE,GL_OBJECT_LINEAR);
    glTexGenfv(GL_T,GL_OBJECT_PLANE,T);

    glTexGeni(GL_R,GL_TEXTURE_GEN_MODE,GL_OBJECT_LINEAR);
    glTexGenfv(GL_R,GL_OBJECT_PLANE,R);

    glTexGeni(GL_Q,GL_TEXTURE_GEN_MODE,GL_OBJECT_LINEAR);
    glTexGenfv(GL_Q,GL_OBJECT_PLANE,Q);

    glDisable(GL_TEXTURE_GEN_T);
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_R);
    glDisable(GL_TEXTURE_GEN_Q);
    */


    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    glDisable(GL_CULL_FACE);

    eCoord camPos = cam->CameraGlancePos(); 
    // eWallRim::Bound( camPos, 10 );

    if ( se_focus3D )
    {
        // 3D fork
        se_ClearFocusGround();
    }
    else if (sr_upperSky || se_BlackSky()){
        if (se_BlackSky()){
            //glDisable(GL_TEXTURE);
            glDisable(GL_TEXTURE_2D);

            glColor3f(0,0,0);

            if ( z < se_lowerSkyHeight )
                infinity_xy_plane(cam->CameraPos(), cam->CameraDir(), se_lowerSkyHeight);

            glEnable(GL_TEXTURE_2D);
        }
        else {
            TexMatrix();
            glLoadIdentity();
            glScalef(se_upperSkyScale,se_upperSkyScale,se_upperSkyScale);

            se_SelectUpperSky();

            glColor3f(se_upperSkyColorR,se_upperSkyColorG,se_upperSkyColorB);

            if ( z < se_upperSkyHeight )
                infinity_xy_plane(cam->CameraPos(), cam->CameraDir(), se_upperSkyHeight);
        }
    }

    if (sr_lowerSky && !sr_highRim && !se_focus3D){
        paint_sr_lowerSky(this, viewer,sr_upperSky, cam);
    }

    // 3D fork: from down in a valley, the floor plane is overhead; don't draw it
    if (floor && !se_CameraInValley( cam )){
        sr_DepthOffset(false);

        su_FetchAndStoreSDLInput();
        int floorDetail = sr_floorDetail;

        // no multitexturing without alpha blending
        if ( !sr_alphaBlend && floorDetail > rFLOOR_TEXTURE )
            floorDetail = rFLOOR_TEXTURE;

        switch(floorDetail){
        case rFLOOR_OFF:
            break;
        case rFLOOR_GRID:
            {
	#define SIDELEN   (se_GridSize())
	#define EXTENSION 10

                eCoord center = cam->CameraPos() + cam->CameraDir() * (SIDELEN * EXTENSION * .8);

                REAL x=center.x;
                REAL y=center.y;
                int xn=static_cast<int>(x/SIDELEN);
                int yn=static_cast<int>(y/SIDELEN);


                //glDisable(GL_TEXTURE);
                glDisable(GL_TEXTURE_2D);

	#define INTENSITY(x,xx) (1-(((x)-(xx))*((x)-(xx))/(EXTENSION*SIDELEN*EXTENSION*SIDELEN)))


                BeginLines();
                for(int i=xn-EXTENSION;i<=xn+EXTENSION;i++){
                    REAL intens=INTENSITY(i*SIDELEN,x);
                    if (intens<0) intens=0;
                    se_glFloorColor(intens*se_FloorAlpha3D(),intens);
                    glVertex2f(i*SIDELEN,y-SIDELEN*(EXTENSION+1));
                    glVertex2f(i*SIDELEN,y+SIDELEN*(EXTENSION+1));
                }
                for(int j=yn-EXTENSION;j<=yn+EXTENSION;j++){
                    REAL intens=INTENSITY(j*SIDELEN,y);
                    if (intens<0) intens=0;
                    se_glFloorColor(intens*se_FloorAlpha3D(),intens);
                    glVertex2f(x-(EXTENSION+1)*SIDELEN,j*SIDELEN);
                    glVertex2f(x+(EXTENSION+1)*SIDELEN,j*SIDELEN);
                }
                RenderEnd();
            }
            break;

        case rFLOOR_TEXTURE:
            TexMatrix();
            glLoadIdentity();
            glScalef(1/se_GridSize(),1/se_GridSize(),1.);

            se_glFloorTexture();
            se_glFloorColor(flooralpha*se_FloorAlpha3D());

            infinity_xy_plane( cam->CameraPos(), cam->CameraDir()); 

            /* old way: draw every triangle
            for(int i=eFace::faces.Len()-1;i>=0;i--){
            eFace *f=eFace::faces(i);

            if (f->visHeight[viewer]<z){
            glBegin(GL_TRIANGLES);
            for(int j=0;j<=2;j++){
            glVertex3f(f->p[j]->x,f->p[j]->y,0);
            }
            glEnd();
            }
            }
            */

            break;

        case rFLOOR_TWOTEXTURE:
            se_glFloorColor(flooralpha*se_FloorAlpha3D());

            TexMatrix();
            glLoadIdentity();
            REAL gs = 1/se_GridSize();
            glScalef(0.01*gs,gs,1.);

            se_glFloorTexture_a();
            infinity_xy_plane( cam->CameraPos(), cam->CameraDir()); 

            se_glFloorColor(flooralpha*se_FloorAlpha3D());

            TexMatrix();
            glLoadIdentity();
            glScalef(gs,.01*gs,1.);

            se_glFloorTexture_b();

            glDepthFunc(GL_LEQUAL);
            glBlendFunc(GL_SRC_ALPHA,GL_ONE);
            infinity_xy_plane( cam->CameraPos(), cam->CameraDir() );
            glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);

            break;
        }
    }

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
	
    TexMatrix();
    glLoadIdentity();
    ModelMatrix();

    //  glDisable(GL_TEXTURE_GEN_S);
    //  glDisable(GL_TEXTURE_GEN_T);
    //  glDisable(GL_TEXTURE_GEN_Q);
    //  glDisable(GL_TEXTURE_GEN_R);

    if(eWalls){
        {
            su_FetchAndStoreSDLInput();
    
            se_FocusFog( true );
            eWallRim::RenderAll( cam );
        }

        // 3D fork: the city, raised surfaces
        RenderEnd();
        if ( se_cityHook3D )
        {
            se_cityHook3D( cam );
        }
        if ( se_focus3D )
        {
            se_FocusFog( false );
            se_RenderFocusSky( cam->CameraPos() );
            se_FocusFog( true );
        }
        se_RenderTerrain( cam );
        se_FocusFog( false );
        if ( !se_cityZonesHook3D || !se_cityZonesHook3D( cam ) )
        {
            se_RenderZones3D( cam );
        }
        se_RenderPits();

        if (sr_lowerSky && sr_highRim && !se_focus3D){
            //      glEnable(GL_TEXTURE_GEN_S);
            //      glEnable(GL_TEXTURE_GEN_T);
            //      glEnable(GL_TEXTURE_GEN_Q);
            //      glEnable(GL_TEXTURE_GEN_R);

            paint_sr_lowerSky(this, viewer,sr_upperSky, cam);

            //      glDisable(GL_TEXTURE_GEN_S);
            //      glDisable(GL_TEXTURE_GEN_T);
            //      glDisable(GL_TEXTURE_GEN_Q);
            //      glDisable(GL_TEXTURE_GEN_R);

            TexMatrix();
            glLoadIdentity();
            ModelMatrix();
        }
    }

    sr_CheckGLError();

    if (eWalls){
        // send out sensors to find walls close to the camera
        if ( z < 3 )
        {
            eCamera const * camera = cam;
            if( camera && camera->Center() )
            {
                eCoord dir = camera->CameraDir().Turn(1,.5);
                for(int i = 8; i > 0; --i)
                {
                    dir = dir.Turn(sqrt(.5),sqrt(.5));
                    eZNearSensor s( camera->Center(), camPos, dir, zNear, camera );
                    s.Detect();
                }
            }
        }

        // glDisable(GL_CULL_FACE);
        // draw_eWall(this,viewer,0,zNear,cam);

        /*
        #ifdef DEBUG
        for(int i=sg_netPlayerWalls.Len()-1;i>=0;i--){
          glMatrixMode(GL_MODELVIEW);
          glPushMatrix();
          if (sg_netPlayerWalls(i)->Preliminary())
        glTranslatef(0,0,4);
          else
        glTranslatef(0,0,8);
          if (sg_netPlayerWalls(i)->Wall())
        sg_netPlayerWalls(i)->Wall()->RenderList(false);
          glPopMatrix();
          }
        #endif
        */

        /*
        static int oldlen=0;
        int newlen=sg_netPlayerWalls.Len();
        if (newlen!=oldlen){
          con << "Number of player eWalls now " << newlen << '\n';
          oldlen=newlen;
        }
        */

    }

    sr_CheckGLError();

    if (gameObjects)
        eGameObject::RenderAll(this, cam);

    eDebugLine::Render();
#ifdef DEBUG

    ePath::RenderLast();

    if (debug_grid){
        //glDisable(GL_TEXTURE);
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_LIGHTING);
        BeginLines();

        int i;
        for(i=edges.Len()-1;i>=0;i--){
            eHalfEdge *e=edges[i];
            if (e->Face())
                glColor4f(1,1,1,1);
            else
                glColor4f(0,0,1,1);

            glVertex3f(e->Point()->x,e->Point()->y,10);
            glVertex3f(e->Point()->x,e->Point()->y,15);
            glVertex3f(e->Point()->x,e->Point()->y,.1);
            glVertex3f(e->other->Point()->x,e->other->Point()->y,.1);
            glVertex3f(e->other->Point()->x,e->other->Point()->y,10);
            glVertex3f(e->other->Point()->x,e->other->Point()->y,15);

        }

        for(i=points.Len()-1;i>=0;i--){
            ePoint *p=points[i];
            glColor4f(1,0,0,1);
            glVertex3f(p->x,p->y,0);
            glVertex3f(p->x,p->y,(p->GetRefcount()+1)*5);
        }
        /*
        for(int i=sg_netPlayerWalls.Len()-1;i>=0;i--){
          eEdge *e=sg_netPlayerWalls[i]->Edge();
        glColor4f(0,1,0,1);

          glVertex3f(e->Point()->x,e->Point()->y,5);
          glVertex3f(e->Point()->x,e->Point()->y,10);
          glVertex3f(e->Point()->x,e->Point()->y,10);
          glVertex3f(e->other->Point()->x,e->other->Point()->y,10);
          glVertex3f(e->other->Point()->x,e->other->Point()->y,10);
          glVertex3f(e->other->Point()->x,e->other->Point()->y,5);
        }
        */
        RenderEnd();
    }
#endif

}
#endif

void eGrid::Render( eCamera* cam, int viewer, REAL& zNear ){
    if (!sr_glOut)
        return;
#ifndef DEDICATED
    // 3D fork: the walls around the arena are drawn differently in the calm view
    static bool lastFocus = se_focus3D;
    if ( lastFocus != se_focus3D )
    {
        lastFocus = se_focus3D;
        rDisplayList::ClearAll();
    }

    ProjMatrix();

    z=cam->CameraZ();
    if ( zNear > z )
    {
        zNear = z;
    }

	if (sr_floorMirror){
		ModelMatrix();
		glScalef(1,1,-1);

		if (z>10) z=10;
		glFrontFace((cam->MirrorView())?GL_CCW:GL_CW);

		bool us=false;
		bool ls=false;

		if (sr_floorMirror>=rMIRROR_ALL){
			us=sr_upperSky;
			ls=sr_lowerSky;
		}
		else if (sr_floorMirror>=rMIRROR_WALLS){
			if (sr_lowerSky)
				ls=true;
			else if (sr_upperSky)
				us=true;
		}

		cam->SetRenderingMain(false && cam->CameraMain());
		display_simple(cam, viewer,false,
					   us,ls,
					   0,
					   sr_floorMirror>=rMIRROR_WALLS,
					   sr_floorMirror>=rMIRROR_OBJECTS,
					   zNear);
		z=cam->CameraZ();
		glFrontFace((cam->MirrorView())?GL_CW:GL_CCW);
		ModelMatrix();
		glScalef(1,1,-1);


		cam->SetRenderingMain(true && cam->CameraMain());
		display_simple(cam, viewer,true,
					   sr_upperSky,sr_lowerSky,
					   1-sr_floorMirror_strength,
					   true,true,zNear);

	}
	else
	{
		glFrontFace((cam->MirrorView())?GL_CW:GL_CCW);
		cam->SetRenderingMain(true && cam->CameraMain());
		display_simple(cam, viewer,true,
					   sr_upperSky,sr_lowerSky,
					   1,
					   true,true,zNear);
	}
	
#ifdef EVENT_DEB
    //  for(int i=eEdge_crossing.Len()-1;i>=0;i--){
    //    eEdge_crossing(i)->Render();
    //  }
#endif
#endif
}


//void eEdgeViewer::Render(){}

/*
void eViewerCrossesEdge::Render(){
#ifndef DEDICATED
  ePoint *p1=e->Point();
  ePoint *p2=e->other->Point();

  REAL timeLeft=value-se_GameTime();

  REAL h;

  if (viewer==1){
    if (timeLeft>0){
      h=timeLeft+4;
      glColor4f(0,0,1,.5);
    }
    else{
      h=-timeLeft+4;
      glColor4f(1,0,0,.5);
    }

    //  else
    //glColor4f(1,0,0,.5);

    static rTexture ArmageTron_invis_eWall(rTEX_WALL,"textures/eWall2.png",1,0);
    
    ArmageTron_invis_eWall.Select();
    
    eWall::Render_helper(e,(p1->x+p1->y)/4,(p2->x+p2->y)/4,h,1,4);
  }
#endif
}
*/

#endif


