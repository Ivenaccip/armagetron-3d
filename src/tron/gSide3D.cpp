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
#include "gSensor.h"
#include "gWall.h"
#include "nNetwork.h"
#include "tConfiguration.h"

#ifndef DEDICATED
#include "rRender.h"
#include "rScreen.h"
#include "gScreen3D.h"
#include "rViewport.h"
#include "uTouch.h"
#include "tSysTime.h"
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
        char const * power;
        char const * help;
    };

    SideInfo const sg_infos[ gSide3D::Count ] =
    {
        { eTeam::ForcedBlue,   gSide3D::Red,    1,   "salto", "SALTO", .15f, .45f, 1,
          "$side3d_blue_text", "$side3d_blue_power", "$side3d_blue_help" },
        { eTeam::ForcedRed,    gSide3D::Blue,   1,   "bola",  "BOLA",  .95f, .15f, .12f,
          "$side3d_red_text", "$side3d_red_power", "$side3d_red_help" },
        { eTeam::ForcedGreen,  gSide3D::Orange, 2,   "muro",  "MURO",  .05f, .7f,  .2f,
          "$side3d_green_text", "$side3d_green_power", "$side3d_green_help" },
        { eTeam::ForcedOrange, gSide3D::Green,  1.5, "aro",   "ARO",   1,    .45f, .02f,
          "$side3d_orange_text", "$side3d_orange_power", "$side3d_orange_help" },
    };

    gSide3D::Side Chosen()
    {
        return sg_side >= 0 && sg_side < gSide3D::Count ? static_cast< gSide3D::Side >( sg_side ) : gSide3D::Blue;
    }

    // who fights whom: the side picked and the one opposite to it, or two others in a duel
    bool sg_duel = false;
    gSide3D::Side sg_duelSides[2] = { gSide3D::Blue, gSide3D::Red };

    gSide3D::Side Mine()
    {
        return sg_duel ? sg_duelSides[0] : Chosen();
    }

    // None: neutral
    gSide3D::Side Rival()
    {
        return sg_duel ? sg_duelSides[1] : sg_infos[ Chosen() ].rival;
    }

    REAL const sg_growSeconds = 6;      // green: how long the walls stay high
    REAL const sg_shotSpeed = 45;       // red and orange: how much faster than the cycle
    REAL const sg_ballRange = 150;      // red: how far the ball flies
    REAL const sg_ballHole = 5;         // red: radius of the hole
    REAL const sg_pitRadius = 6;        // orange: size of the pit
    REAL const sg_pitDelay = .3;        // orange: seconds between the landing and the pit
    REAL const sg_pitSeconds = 10;      // orange: how long the floor is gone

    // how far a ring flies: far enough ahead to turn away from the pit
    REAL RingRange( REAL speed )
    {
        return 14 + speed * REAL( 1.2 );
    }

    // looks for a wall of a green cycle that somebody would hit if it grew now
    class GrownWallSensor: public gSensor
    {
    public:
        GrownWallSensor( gCycle * victim, gCycle const & owner )
        : gSensor( victim, victim->Position(), victim->Direction() ), owner_( owner ), z_( victim->Z3D() ) {}

        ePassEdgeResult PassEdge( eWall const * w, REAL time, REAL a, int r ) override
        {
            gPlayerWall const * wall = dynamic_cast< gPlayerWall const * >( w );
            if ( wall && wall->Cycle() == &owner_ && wall->IsDangerous( a, owner_.LastTime() ) )
            {
                REAL const base = wall->BaseZ( a );
                if ( eTerrain::VerticalOverlap( z_, z_ + 1, base, base + owner_.WallHeight3D() ) )
                {
                    low = true;
                }
                else if ( eTerrain::VerticalOverlap( z_, z_ + 1, base, base + gCycle::GrownWallHeight3D() ) )
                {
                    high = true;
                }
            }
            // on to the next wall, unless this one stops the victim anyway
            return high || low ? gSensor::PassEdge( w, time, a, r ) : eContinue;
        }

        bool low = false;   // one that is in the way already
        bool high = false;  // one that only gets in the way by growing

    private:
        gCycle const & owner_;
        REAL z_;
    };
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
        left_ = ring ? RingRange( owner.Speed() ) : sg_ballRange;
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
            gWallRim const * building = dynamic_cast< gWallRim const * >( w );
            if ( building && building->PassesOver3D( base_, a ) )
            {
                return eContinue;
            }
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

bool gSide3D::InPlay()
{
    return sg_inPlay;
}

bool gSide3D::Enabled()
{
    return sg_sides;
}

void gSide3D::StartDuel( Side mine, Side rival )
{
    sg_duel = true;
    sg_duelSides[0] = mine;
    sg_duelSides[1] = rival;
}

void gSide3D::EndDuel()
{
    sg_duel = false;
}

void gSide3D::TeamColor( Side side, REAL rgb[3] )
{
    // (the same as in eTeam.cpp, TEAM_RED_1 and so on)
    static REAL const colors[ Count ][3] = { { 4, 8, 15 }, { 15, 1, 1 }, { 0, 15, 4 }, { 15, 6, 0 } };
    for ( int i = 0; i < 3; ++i )
    {
        rgb[i] = side == None ? .8 : colors[ side ][i] / 15;
    }
}

char const * gSide3D::Name( Side side )
{
    return side == None ? "$side3d_neutral_text" : sg_infos[ side ].text;
}

void gSide3D::Apply( bool inPlay )
{
    sg_inPlay = inPlay;
    Side const mine = inPlay ? Mine() : Blue, rival = inPlay ? Rival() : Red;
    eTeam::forcedColor[0] = sg_infos[ mine ].color;
    eTeam::forcedColor[1] = rival == None ? eTeam::ForcedWhite : sg_infos[ rival ].color;
    // decks in colors that are not those of the teams
    bool const blue = mine == Blue || rival == Blue;
    bool const warm = mine == Green || mine == Orange || rival == Green || rival == Orange;
    eTerrain::SetPalette( !warm ? eTerrain::Warm : blue ? eTerrain::Neutral : eTerrain::Cool );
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
    // neutral cycles have the same power as those they fight
    return cycle.Team()->NumHumanPlayers() > 0 || Rival() == None ? Mine() : Rival();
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

bool gSide3D::BotPower( gCycle & cycle, REAL luck, int & turn, REAL & wait )
{
    wait = 0;
    turn = 0;
    Side const side = Of( cycle );
    if ( MayJump( cycle ) || cycle.Airborne3D() || cycle.Inverted3D() || cycle.Nitro3D( cycle.LastTime() ) < sg_infos[ side ].cost ||
         ( side == Green && cycle.WallsGrown3D() ) )
    {
        return false;
    }

    eCoord const pos = cycle.Position(), dir = cycle.Direction();
    REAL const speed = cycle.Speed();
    auto free = [&]( eCoord const & where, REAL range )
    {
        gSensor sensor( &cycle, pos, where );
        sensor.detect( range );
        return sensor.ehit ? sensor.hit : range;
    };

    // orange: which way to go after throwing the ring, there must be a lot of room
    if ( side == Orange )
    {
        REAL const left = free( dir.Turn( 0, 1 ), 40 ), right = free( dir.Turn( 0, -1 ), 40 );
        turn = left > right ? -1 : 1;
        if ( std::max( left, right ) < speed * REAL( .8 ) || !cycle.CanMakeTurn( turn ) )
        {
            return false;
        }
        wait = .25;
    }

    // red: what the ball would hit
    REAL wall = 0;
    if ( side == Red )
    {
        gSensor ahead( &cycle, pos, dir );
        ahead.detect( 60 );
        if ( !ahead.ehit || ahead.type == gSENSOR_RIM || ahead.hit < 6 )
        {
            return false;
        }
        wall = ahead.hit;
        // no way out to the sides: open one ahead, and take it
        if ( wall < speed * 1.5 && free( dir.Turn( 0, 1 ), 25 ) + free( dir.Turn( 0, -1 ), 25 ) < 30 )
        {
            wait = wall / ( speed + sg_shotSpeed ) + REAL( .1 );
            UsePower( cycle );
            return true;
        }
    }

    // orange: where the ring lands
    REAL const range = RingRange( speed );
    eCoord const land = pos + dir * range;

    tList< eGameObject > const & objects = cycle.Grid()->GameObjects();
    if ( side == Orange )
    {
        // not in front of a friend
        for ( int i = objects.Len() - 1; i >= 0; --i )
        {
            gCycle * friendly = dynamic_cast< gCycle * >( objects( i ) );
            if ( friendly && friendly != &cycle && friendly->Alive() && friendly->Team() == cycle.Team() &&
                 ( friendly->Position() - land ).NormSquared() < 30 * 30 )
            {
                return false;
            }
        }
    }

    for ( int i = objects.Len() - 1; i >= 0; --i )
    {
        gCycle * enemy = dynamic_cast< gCycle * >( objects( i ) );
        if ( !enemy || !enemy->Alive() || enemy->Team() == cycle.Team() )
        {
            continue;
        }
        eCoord const to = enemy->Position() - pos;
        REAL const ahead = eCoord::F( to, dir ), aside = fabs( to * dir );

        bool now = false;
        switch ( side )
        {
        case Red:
            // it hides behind that wall
            now = ahead > wall + 2 && ahead < wall + 50 && aside < 10 && luck < .3;
            break;

        case Green:
            if ( to.NormSquared() < 100 * 100 )
            {
                // above or below one of our walls, or flying over it: that wall gets in the
                // way. A wall that is in the way already only hides what is behind it.
                GrownWallSensor sensor( enemy, cycle );
                sensor.detect( enemy->Speed() * REAL( 1.6 ) );
                now = sensor.high ? luck < .7 : sensor.low && luck < ( enemy->Airborne3D() || MayJump( *enemy ) ? .6 : .06 );
            }
            break;

        case Orange:
            {
                // it will drive over the place where the ring lands, soon after the floor is gone
                REAL const open = range / ( speed + sg_shotSpeed ) + sg_pitDelay;
                eCoord const way = land - enemy->Position();
                REAL const when = eCoord::F( way, enemy->Direction() ) / std::max( enemy->Speed(), REAL( 1 ) );
                now = when > open - REAL( .15 ) && when < open + 1 && fabs( way * enemy->Direction() ) < sg_pitRadius * REAL( .8 ) &&
                      fabs( enemy->Z3D() - cycle.Z3D() ) < 1 && luck < .6;
            }
            break;

        default:
            break;
        }

        if ( now )
        {
            UsePower( cycle );
            return true;
        }
    }
    return false;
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
// four panels next to each other, each one with a cycle in its color
class gSideScreen: public gScreen3D
{
public:
    explicit gSideScreen( int side ): side_( side ) {}

    bool chosen = false;
    int Side() const { return side_; }

protected:
    void Draw() override
    {
        // big enough to show the whole cycle in a quarter of the screen
        double const now = tSysTimeFloat();
        Flat();
        for ( int i = 0; i < gSide3D::Count; ++i )
        {
            SideInfo const & info = sg_infos[i];
            Tint const color = { info.r, info.g, info.b };
            bool const marked = i == side_;
            REAL & grown = grown_[i];
            grown += ( ( marked ? 1 : 0 ) - grown ) * std::min( 1.0, ( now - last_ ) * 10 );
            Box( Left( i ), -1, Left( i + 1 ), 1, Tint{ 0, 0, 0 }, .75f );
            Box( Left( i ), -1, Left( i + 1 ), 1, color, .1f + .12f * grown, .3f + .25f * grown );
        }
        last_ = now;

        for ( int i = 0; i < gSide3D::Count; ++i )
        {
            Cycle( i, now );
        }

        Flat();
        Tint const white = { 1, 1, 1 };
        float const width = .5f;
        for ( int i = 0; i < gSide3D::Count; ++i )
        {
            SideInfo const & info = sg_infos[i];
            float const x = ( Left( i ) + Left( i + 1 ) ) / 2, g = grown_[i];
            Tint const light = { .35f + .65f * info.r, .35f + .65f * info.g, .35f + .65f * info.b };
            Text( x, -.3f, .2f, tOutput( info.text ), light, 0, width * .85f );
            Text( x, -.47f, .12f, tOutput( info.power ), white, 0, width * .85f );
            Lines( x, -.57f, .08f, tOutput( info.help ), Tint{ .85f, .88f, .92f }, width * .86f );
            Glow( i, g );
        }
        Box( -1, .78f, 1, 1, Tint{ 0, 0, 0 }, 0, .7f );
        Text( 0, .87f, .15f, tOutput( "$side3d_menu_text" ), white, 0, 1.2f );
        glColor4f( 1, 1, 1, 1 );
    }

    void Key( SDL_Keycode key ) override
    {
        switch ( key )
        {
        case SDLK_LEFT:
        case SDLK_UP:
            side_ = ( side_ + gSide3D::Count - 1 ) % gSide3D::Count;
            break;
        case SDLK_RIGHT:
        case SDLK_DOWN:
            side_ = ( side_ + 1 ) % gSide3D::Count;
            break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            Pick();
            break;
        default:
            break;
        }
    }

    void Tap( float x, float, bool down ) override
    {
        int const side = std::max( 0, std::min( gSide3D::Count - 1, static_cast< int >( ( x + 1 ) * gSide3D::Count / 2 ) ) );
        if ( down )
        {
            side_ = touched_ = side;
        }
        else
        {
            // (a finger that slid to another panel changed its mind)
            if ( touched_ == side )
            {
                Pick();
            }
            touched_ = -1;
        }
    }

private:
    static float Left( int side ) { return side * 2.0f / gSide3D::Count - 1; }

    void Pick()
    {
        chosen = true;
        Close();
    }

    void Glow( int side, float alpha )
    {
        SideInfo const & info = sg_infos[ side ];
        Tint const light = { .4f + .6f * info.r, .4f + .6f * info.g, .4f + .6f * info.b };
        if ( alpha > .02f )
        {
            Frame( Left( side ), -1, Left( side + 1 ), 1, light, alpha, .009f );
        }
    }

    void Cycle( int side, double now )
    {
        SideInfo const & info = sg_infos[ side ];
        rViewport port( side / REAL( gSide3D::Count ), .36, 1 / REAL( gSide3D::Count ), .56 );
        port.Select();

        sr_ResetRenderState( false );
        glClear( GL_DEPTH_BUFFER_BIT );
        glEnable( GL_DEPTH_TEST );
        glDepthMask( GL_TRUE );
        glDisable( GL_CULL_FACE );
        glDisable( GL_BLEND );
        port.Perspective( 40, .1, 50 );
        ModelMatrix();
        IdentityMatrix();
        REAL const zoom = REAL( 3.1 ) - REAL( .35 ) * grown_[ side ];
        gluLookAt( zoom * .94, 0, zoom * .5, 0, 0, .25, 0, 0, 1 );
        // the marked one turns, the others show their side
        turn_[ side ] += grown_[ side ] * std::min( .1, now - lastTurn_[ side ] ) * 60;
        lastTurn_[ side ] = now;
        glRotatef( 55 + turn_[ side ], 0, 0, 1 );

        // the floor it stands on, adding light to the panel
        glDisable( GL_TEXTURE_2D );
        glDisable( GL_LIGHTING );
        glEnable( GL_BLEND );
        glBlendFunc( GL_ONE, GL_ONE );
        glDepthMask( GL_FALSE );
        glBegin( GL_LINES );
        for ( int i = -4; i <= 4; ++i )
        {
            for ( int j = 0; j < 4; ++j )
            {
                REAL const at = i * REAL( .4 ), a = j == 0 ? -1.6 : j == 1 || j == 2 ? 0 : 1.6;
                float const alpha = j == 1 || j == 2 ? .7f * ( 1 - std::abs( i ) / 5.0f ) : 0;
                glColor4f( info.r * alpha, info.g * alpha, info.b * alpha, 1 );
                glVertex3f( a, at, 0 );
                glVertex3f( at, a, 0 );
            }
        }
        glEnd();
        glDisable( GL_BLEND );
        glDepthMask( GL_TRUE );

        GLfloat const ambient[4] = { .45f, .45f, .45f, 1 }, light[4] = { 1, 1, 1, 1 }, soft[4] = { .45f, .5f, .6f, 1 };
        GLfloat const from[4] = { 5, 3, 6, 0 }, back[4] = { -5, -4, 3, 0 };
        glMaterialfv( GL_FRONT_AND_BACK, GL_SPECULAR, soft );
        glMaterialfv( GL_FRONT_AND_BACK, GL_DIFFUSE, light );
        glMaterialfv( GL_FRONT_AND_BACK, GL_AMBIENT, light );
        glLightfv( GL_LIGHT0, GL_AMBIENT, ambient );
        glLightfv( GL_LIGHT0, GL_DIFFUSE, light );
        glLightfv( GL_LIGHT0, GL_POSITION, from );
        glLightfv( GL_LIGHT1, GL_DIFFUSE, soft );
        glLightfv( GL_LIGHT1, GL_POSITION, back );
        glEnable( GL_LIGHT0 );
        glEnable( GL_LIGHT1 );
        glEnable( GL_LIGHTING );
        gRealColor color;
        REAL rgb[3];
        gSide3D::TeamColor( static_cast< gSide3D::Side >( side ), rgb );
        color.r_ = rgb[0];
        color.g_ = rgb[1];
        color.b_ = rgb[2];
        // turning around its middle
        glTranslatef( .3, 0, 0 );
        sg_RenderCycleModel3D( color, turn_[ side ] * 4 );
        glDisable( GL_LIGHT0 );
        glDisable( GL_LIGHT1 );
        glDisable( GL_LIGHTING );
        rViewport::s_viewportFullscreen.Select();
    }

    int side_;
    int touched_ = -1;
    REAL grown_[ gSide3D::Count ] = {};     // how much each panel stands out, 0 to 1
    REAL turn_[ gSide3D::Count ] = {};
    double lastTurn_[ gSide3D::Count ] = {};
    double last_ = 0;
};

bool gSide3D::Choose()
{
    gSideScreen screen( Chosen() );
    screen.Show();
    if ( screen.chosen )
    {
        sg_side = screen.Side();
    }
    return screen.chosen;
}

gSide3D::Side gSide3D::Picked()
{
    return Chosen();
}
#endif
