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

#include "gSide3D.h"

#include "eAdvWall.h"
#include "eGrid.h"
#include "eTeam.h"
#include "eTerrain.h"
#include "gCycle.h"
#include "gExplosion.h"
#include "gPlayLog.h"
#include "gWall.h"
#include "nNetwork.h"
#include "tConfiguration.h"

#ifndef DEDICATED
#include "rRender.h"
#include "uMenu.h"
#include "uTouch.h"
#endif

#include <algorithm>
#include <cmath>

namespace
{
    bool sg_sides = false;
    tSettingItem< bool > sg_sidesConf( "SIDES_3D", sg_sides );

    int sg_side = gSide3D::Blue;
    tConfItem< int > sg_sideConf( "SIDE_3D", sg_side );

    bool sg_inPlay = false;

    struct SideInfo
    {
        int color;                  // of the team
        gSide3D::Side rival;
        REAL cost;                  // nitro; a full bar is CYCLE_NITRO_3D
        char const * log;           // name in the game diary
        char const * button;        // name on the button on the screen
        float r, g, b;              // color of the button and of what the power throws
        char const * text;
        char const * help;
    };

    SideInfo const sg_infos[ gSide3D::Count ] =
    {
        { eTeam::ForcedBlue,   gSide3D::Red,    1,   "salto", "SALTO", .15f, .45f, 1,
          "$side3d_blue_text",   "$side3d_blue_help" },
        { eTeam::ForcedRed,    gSide3D::Blue,   1,   "bola",  "BOLA",  .95f, .15f, .12f,
          "$side3d_red_text",    "$side3d_red_help" },
        { eTeam::ForcedGreen,  gSide3D::Orange, 2,   "muro",  "MURO",  .05f, .7f,  .2f,
          "$side3d_green_text",  "$side3d_green_help" },
        { eTeam::ForcedOrange, gSide3D::Green,  1.5, "aro",   "ARO",   1,    .45f, .02f,
          "$side3d_orange_text", "$side3d_orange_help" },
    };

    gSide3D::Side Chosen()
    {
        return sg_side >= 0 && sg_side < gSide3D::Count ? static_cast< gSide3D::Side >( sg_side ) : gSide3D::Blue;
    }

    REAL const sg_growSeconds = 6;      // green: how long the walls stay high
    REAL const sg_shotSpeed = 45;       // red and orange: how much faster than the cycle
    REAL const sg_ballRange = 150;      // red: how far the ball flies
    REAL const sg_ballHole = 5;         // red: radius of the hole
    REAL const sg_pitRadius = 6;        // orange: size of the pit
    REAL const sg_pitDelay = .3;        // orange: seconds between the landing and the pit
    REAL const sg_pitSeconds = 10;      // orange: how long the floor is gone
}

// what red and orange throw. It flies straight on, close to the floor: up ramps, and down
// where the floor ends.
class gShot3D: public eReferencableGameObject
{
public:
    gShot3D( gCycle & owner, bool ring )
    : eReferencableGameObject( owner.Grid(), owner.Position(), owner.Direction(), owner.CurrentFace(), true ),
      owner_( &owner ), ring_( ring ), ownDistance_( owner.GetDistance() ), base_( owner.Z3D() )
    {
        dir = dir * ( 1 / dir.Norm() );
        lastTime = owner.LastTime();
        speed_ = owner.Speed() + sg_shotSpeed;
        // far enough ahead to turn away from the pit
        left_ = ring ? 14 + owner.Speed() * REAL( 1.2 ) : sg_ballRange;
        z = base_ + REAL( .5 );
        AddToList();
    }

    bool Timestep( REAL currentTime ) override
    {
        eTerrain & terrain = eTerrain::Current();
        // short steps, to follow ramps
        while ( lastTime < currentTime && left_ > 0 && !stopped_ )
        {
            REAL step = std::min( std::min( REAL( .5 ), left_ ), ( currentTime - lastTime ) * speed_ );
            REAL next = step < ( currentTime - lastTime ) * speed_ ? lastTime + step / speed_ : currentTime;
            Move( pos + dir * step, lastTime, next );
            left_ -= step;

            terrain.SetTime( next );
            REAL floor = terrain.HeightBelow( pos, base_ + 1 );
            if ( floor >= base_ - REAL( .6 ) )
            {
                base_ = floor;
                fall_ = 0;
            }
            else
            {
                fall_ += 20 * ( next - lastTime );
                base_ = std::max( floor, base_ - fall_ * ( next - lastTime ) );
            }
            z = base_ + REAL( .5 );
            lastTime = next;
        }
        lastTime = currentTime;

        if ( left_ > 0 && !stopped_ && base_ > -3 )
        {
            return false;
        }

        SideInfo const & info = sg_infos[ ring_ ? gSide3D::Orange : gSide3D::Red ];
        if ( ring_ && base_ > -1 )
        {
            int surface;
            terrain.SetTime( currentTime );
            terrain.Support( pos, base_ + REAL( .5 ), surface );
            terrain.AddPit( pos, sg_pitRadius, surface, currentTime + sg_pitDelay,
                            currentTime + sg_pitDelay + sg_pitSeconds, owner_->Player() ? owner_->Player()->ID() : -1 );
        }
        else if ( hitWall_ )
        {
            gRealColor color;
            color.r_ = info.r;
            color.g_ = info.g;
            color.b_ = info.b;
            tNEW( gExplosion )( grid, pos, currentTime, color, owner_, sg_ballHole, base_ );
        }
        return true;
    }

    ePassEdgeResult PassEdge( const eWall * w, REAL time, REAL a, int ) override
    {
        if ( dynamic_cast< eWallRim const * >( w ) )
        {
            stopped_ = true;
            return eAbort;
        }

        gPlayerWall const * wall = dynamic_cast< gPlayerWall const * >( w );
        if ( ring_ || !wall || !wall->IsDangerous( a, time ) )
        {
            return eContinue;
        }
        // the piece of wall right behind whoever threw it, and what they built since then
        if ( wall->Cycle() == owner_ && wall->Pos( a ) > ownDistance_ - 1 )
        {
            return eContinue;
        }
        REAL wallZ = wall->BaseZ( a );
        REAL height = wall->Cycle() ? wall->Cycle()->WallHeight3D() : sg_WallHeight3D();
        if ( !eTerrain::VerticalOverlap( base_, base_ + 1, wallZ, wallZ + height ) )
        {
            return eContinue;
        }
        stopped_ = hitWall_ = true;
        return eAbort;
    }

    REAL Speed() const override { return speed_; }

#ifndef DEDICATED
    void Render( eCamera const * ) override
    {
        SideInfo const & info = sg_infos[ ring_ ? gSide3D::Orange : gSide3D::Red ];
        glPushAttrib( GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT );
        glDisable( GL_TEXTURE_2D );
        glDisable( GL_LIGHTING );
        glDisable( GL_CULL_FACE );
        glEnable( GL_BLEND );
        glBlendFunc( GL_SRC_ALPHA, GL_ONE );
        glDepthMask( GL_FALSE );
        ModelMatrix();

        REAL const pi = REAL( M_PI );
        if ( ring_ )
        {
            // three flat rings, one inside the other
            for ( int i = 0; i < 3; ++i )
            {
                REAL r = REAL( 1.5 ) - i * REAL( .45 );
                // (triangles, not lines, those are thin on phones; and the color goes inside
                // of glBegin, or gl4es loses it)
                glBegin( GL_TRIANGLES );
                glColor4f( info.r, info.g, info.b, 1 - i * .2f );
                for ( int j = 0; j < 24; ++j )
                {
                    REAL const a0 = j * 2 * pi / 24, a1 = ( j + 1 ) * 2 * pi / 24, in = r - REAL( .2 );
                    eCoord const p[4] = { eCoord( cos( a0 ), sin( a0 ) ) * in, eCoord( cos( a0 ), sin( a0 ) ) * r,
                                          eCoord( cos( a1 ), sin( a1 ) ) * r, eCoord( cos( a1 ), sin( a1 ) ) * in };
                    for ( int v: { 0, 1, 2, 0, 2, 3 } )
                    {
                        glVertex3f( pos.x + p[v].x, pos.y + p[v].y, z );
                    }
                }
                glEnd();
            }
        }
        else
        {
            // a glowing ball: a white core inside its color
            Ball( .75, info.r, info.g, info.b, .55f );
            Ball( .45, 1, .8f, .7f, .9f );
            // and the trail it leaves
            eCoord side = dir.Turn( 0, 1 );
            glBegin( GL_TRIANGLES );
            glColor4f( info.r, info.g, info.b, .7f );
            glVertex3f( pos.x + side.x * .5, pos.y + side.y * .5, z );
            glVertex3f( pos.x - side.x * .5, pos.y - side.y * .5, z );
            glColor4f( info.r, info.g, info.b, 0 );
            glVertex3f( pos.x - dir.x * 7, pos.y - dir.y * 7, z );
            glEnd();
        }
        glPopAttrib();
    }

    bool RendersAlpha() const override { return true; }
#endif

private:
#ifndef DEDICATED
    void Ball( REAL radius, float r, float g, float b, float alpha ) const
    {
        REAL const pi = REAL( M_PI );
        for ( int i = 0; i < 6; ++i )
        {
            REAL low = ( i / REAL( 6 ) - REAL( .5 ) ) * pi, high = ( ( i + 1 ) / REAL( 6 ) - REAL( .5 ) ) * pi;
            glBegin( GL_TRIANGLES );
            glColor4f( r, g, b, alpha );
            for ( int j = 0; j < 12; ++j )
            {
                for ( int v: { 0, 1, 2, 2, 1, 3 } )
                {
                    REAL const a = ( j + v / 2 ) * 2 * pi / 12, up = v % 2 ? high : low;
                    glVertex3f( pos.x + radius * cos( up ) * cos( a ), pos.y + radius * cos( up ) * sin( a ), z + radius * sin( up ) );
                }
            }
            glEnd();
        }
    }
#endif

    tJUST_CONTROLLED_PTR< gCycle > owner_;
    bool ring_;             // a ring (orange) or a ball (red)
    REAL ownDistance_;      // how far the owner had driven when it was thrown
    REAL base_;             // height of the floor below it
    REAL speed_ = 0, left_ = 0, fall_ = 0;
    bool stopped_ = false, hitWall_ = false;
};

bool gSide3D::Enabled()
{
    return sg_sides;
}

void gSide3D::Apply( bool inPlay )
{
    sg_inPlay = inPlay;
    Side mine = inPlay ? Chosen() : Blue;
    eTeam::forcedColor[0] = sg_infos[ mine ].color;
    eTeam::forcedColor[1] = sg_infos[ sg_infos[ mine ].rival ].color;
    eTerrain::SetCoolColors( mine == Green || mine == Orange );
#ifndef DEDICATED
#if SDL_VERSION_ATLEAST(2,0,0)
    if ( inPlay )
    {
        SideInfo const & info = sg_infos[ mine ];
        su_TouchPower( info.button, info.r, info.g, info.b );
    }
    else
    {
        su_TouchPower( "SALTO", .80f, .62f, .08f );
    }
#endif
#endif
}

gSide3D::Side gSide3D::Of( gCycle const & cycle )
{
    if ( !sg_inPlay || !cycle.Team() )
    {
        return None;
    }
    return cycle.Team()->NumHumanPlayers() > 0 ? Chosen() : sg_infos[ Chosen() ].rival;
}

bool gSide3D::MayJump( gCycle const & cycle )
{
    Side side = Of( cycle );
    return side == None || side == Blue;
}

void gSide3D::UsePower( gCycle & cycle )
{
    Side side = Of( cycle );
    if ( sn_GetNetState() == nCLIENT || !cycle.Alive() || MayJump( cycle ) || ( side == Green && cycle.WallsGrown3D() ) ||
         !cycle.SpendNitro3D( sg_infos[ side ].cost ) )
    {
        return;
    }

    if ( side == Green )
    {
        cycle.GrowWalls3D( sg_growSeconds );
    }
    else
    {
        tNEW( gShot3D )( cycle, side == Orange );
    }
    gPlayLog::Power( &cycle, cycle.LastTime(), sg_infos[ side ].log );
}

ePlayerNetID * gSide3D::PitMaker( gCycle const & cycle, int id )
{
    for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
    {
        ePlayerNetID * player = se_PlayerNetIDs( i );
        if ( player->ID() == id )
        {
            return cycle.Player() && eTeam::Enemies( cycle.Team(), player ) ? player : 0;
        }
    }
    return 0;
}

#ifndef DEDICATED
static uMenu * sg_sideMenu = 0;
static bool sg_sideChosen = false;

static void sg_PickSide( int side )
{
    sg_side = side;
    sg_sideChosen = true;
    sg_sideMenu->Exit();
}

// a side in the menu, in its own color; the marked one stands between arrows
class gSideItem: public uMenuItemFunctionInt
{
public:
    gSideItem( uMenu * menu, gSide3D::Side side )
    : uMenuItemFunctionInt( menu, sg_infos[ side ].text, sg_infos[ side ].help, &sg_PickSide, side ), info_( sg_infos[ side ] ) {}

    void Render( REAL x, REAL y, REAL alpha, bool selected ) override
    {
        tColoredString text;
        text << tColoredString::ColorString( .3 + .7 * info_.r, .3 + .7 * info_.g, .3 + .7 * info_.b );
        text << ( selected ? "> " : "" ) << tOutput( info_.text ) << ( selected ? " <" : "" );
        DisplayTextSpecial( x, y, text, selected, alpha, 0 );
    }

private:
    SideInfo const & info_;
};

bool gSide3D::Choose()
{
    uMenu menu( "$side3d_menu_text" );
    // the last one stands on top
    gSideItem orange( &menu, Orange ), green( &menu, Green ), red( &menu, Red ), blue( &menu, Blue );
    uMenuItem * items[ Count ] = { &blue, &red, &green, &orange };
    menu.SetSelected( items[ Chosen() ]->GetID() );

    sg_sideMenu = &menu;
    sg_sideChosen = false;
    menu.Enter();
    sg_sideMenu = 0;
    return sg_sideChosen;
}
#endif
