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

#include "gObserve.h"
#include "gCycle.h"
#include "gSensor.h"
#include "gSide3D.h"
#include "eTerrain.h"
#include "ePlayer.h"
#include "tConfiguration.h"
#include "tConsole.h"
#include "tError.h"
#include "nNetwork.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <ostream>
#include <sstream>
#include <string>

// ------------------------------------------------------------------ path

void gPath3D::Reset( eCoord const & s, eCoord const & d, REAL e )
{
    start = s;
    dir = d;
    end = e;
    voidAt = -1;
    pieces.clear();
}

void gPath3D::Add( REAL from, REAL to, REAL a, REAL b, REAL c )
{
    Piece piece;
    piece.from = from;
    piece.to = to;
    piece.a = a;
    piece.b = b;
    piece.c = c;
    pieces.push_back( piece );
}

REAL gPath3D::ZAt( REAL distance ) const
{
    if ( pieces.empty() )
    {
        return 0;
    }
    Piece const * piece = &pieces.back();
    if ( distance > piece->to )
    {
        distance = piece->to; // beyond the end: the last height
    }
    for ( auto const & p: pieces )
    {
        if ( distance <= p.to )
        {
            piece = &p;
            break;
        }
    }
    eCoord at = start + dir * distance;
    return piece->a * at.x + piece->b * at.y + piece->c;
}

// a ray that only sees walls at the height the cycle would have when it got there
class gPathSensor3D: public gSensor
{
public:
    gPathSensor3D( gCycle * cycle, eCoord const & start, eCoord const & dir, gPath3D const & path )
    : gSensor( cycle, start, dir ), cycle_( cycle ), path_( path ){}

    ePassEdgeResult PassEdge( const eWall * w, REAL time, REAL a, int r ) override
    {
        // the ray parameter time is the distance along the ray
        cycle_->edgeTestZ3d_ = path_.ZAt( time );
        ePassEdgeResult result = gSensor::PassEdge( w, time, a, r );
        cycle_->edgeTestZ3d_ = -1E+20;
        return result;
    }

private:
    gCycle * cycle_;
    gPath3D const & path_;
};

// ------------------------------------------------------------------ names

namespace
{
    // the 8 probe directions, every second ray
    char const * const s_probeDir[ gObserve::Probes ] =
    { "adelante", "adelante_izq", "izq", "atras_izq", "atras", "atras_der", "der", "adelante_der" };

    char const * const s_self[ gObserve::SelfValues ] =
    {
        "velocidad", "altura", "goma_usada", "frenando", "energia_freno", "nitro",
        "en_el_aire", "derrapando", "de_cabeza", "tiempo_de_cabeza", "pendiente", "techo_encima"
    };

    char const * const s_traps[ gObserve::TrapValues ] = { "trampa_aqui", "trampa_adelante" };

    char const * const s_piece[ gObserve::PieceValues ] =
    {
        "pieza_turbo", "pieza_lanzador", "pieza_gravedad", "pieza_adelante", "pieza_izq",
        "pieza_alineada", "turbo_encendido", "turbo_cambia_en"
    };

    char const * const s_enemy[ gObserve::EnemyValues ] =
    { "hay", "adelante", "izq", "altura", "rumbo_adelante", "rumbo_izq" };

    char const * const s_teams[ gObserve::TeamValues ] = { "aliados_vivos", "rivales_vivos" };

    char const * const s_actions[ gObserve::ActionCount ] =
    { "seguir", "izquierda", "derecha", "frenar", "saltar", "derrape_izq", "derrape_der" };

    std::vector< std::string > const & Names()
    {
        static std::vector< std::string > names;
        if ( names.empty() )
        {
            char buf[64];
            for ( int i = 0; i < gObserve::Rays; ++i )
            {
                std::snprintf( buf, sizeof( buf ), "rayo%02d_distancia", i );
                names.push_back( buf );
                std::snprintf( buf, sizeof( buf ), "rayo%02d_rival", i );
                names.push_back( buf );
            }
            for ( int i = 0; i < gObserve::Probes; ++i )
            {
                names.push_back( std::string( "suelo_" ) + s_probeDir[i] + "_10" );
                names.push_back( std::string( "suelo_" ) + s_probeDir[i] + "_30" );
            }
            for ( int i = 0; i < gObserve::Probes; ++i )
            {
                names.push_back( std::string( "techo_" ) + s_probeDir[i] );
            }
            for ( auto name: s_self )
            {
                names.push_back( name );
            }
            for ( auto name: s_traps )
            {
                names.push_back( name );
            }
            for ( auto name: s_piece )
            {
                names.push_back( name );
            }
            for ( int i = 0; i < gObserve::Enemies; ++i )
            {
                for ( auto name: s_enemy )
                {
                    std::snprintf( buf, sizeof( buf ), "rival%d_%s", i + 1, name );
                    names.push_back( buf );
                }
            }
            for ( auto name: s_teams )
            {
                names.push_back( name );
            }
            tASSERT( static_cast< int >( names.size() ) == gObserve::Size );
        }
        return names;
    }

    REAL Clamp( REAL x, REAL low, REAL high )
    {
        if ( !( x >= low ) ) // also catches NaN
        {
            return low;
        }
        return x > high ? high : x;
    }

    char RayType( gSensorWallType type )
    {
        switch ( type )
        {
        case gSENSOR_SELF:     return 'p'; // propia
        case gSENSOR_TEAMMATE: return 'c'; // compañero
        case gSENSOR_ENEMY:    return 'e'; // enemigo
        case gSENSOR_RIM:      return 'b'; // borde de la arena
        default:               return '-'; // nada a la vista
        }
    }

    // free height above p from height z, divided by 10 (1: no deck above)
    REAL Headroom( eTerrain const & terrain, eCoord const & p, REAL z )
    {
        int index;
        REAL ceiling = terrain.CeilingAbove( p, z + REAL( .01 ), index );
        return index >= 0 ? Clamp( ( ceiling - z ) / 10, 0, 1 ) : 1;
    }

    // a trap at about height z at p: seconds until it opens, divided by 5 (0: open, 1: safe)
    REAL Trap( eTerrain const & terrain, eCoord const & p, REAL z, REAL time )
    {
        REAL value = 1;
        for ( int i = terrain.SurfaceCount() - 1; i >= 0; --i )
        {
            eTerrainSurface const & surface = terrain.Surface( i );
            if ( surface.IsTrap() && surface.Contains( p ) && fabs( surface.PlaneHeight( p ) - z ) < 1 )
            {
                REAL v = surface.OpenAt( time ) ? 0 : Clamp( surface.TimeToOpen( time ) / 5, 0, 1 );
                value = v < value ? v : value;
            }
        }
        return value;
    }
}

char const * gObserve::ActionName( int action )
{
    return action >= 0 && action < ActionCount ? s_actions[ action ] : "?";
}

char const * gObserve::Name( int i )
{
    std::vector< std::string > const & names = Names();
    return i >= 0 && i < Size ? names[i].c_str() : "?";
}

// ------------------------------------------------------------------ observe

void gObserve::Apply( gCycle * cycle, int action )
{
    if ( !cycle || !cycle->Alive() )
    {
        return;
    }
    cycle->Act( &gCycle::s_brake, action == Brake ? 1 : 0 );
    switch ( action )
    {
    case Left:
        cycle->Turn( -1 );
        break;
    case Right:
        cycle->Turn( 1 );
        break;
    case Jump:
        // press and release, as a player would (it also lets go of a deck upside down)
        // (on the other sides, that key is for another power; bots use it in gSide3D::BotPower)
        if ( cycle->Inverted3D() || gSide3D::MayJump( *cycle ) )
        {
            cycle->Act( &gCycle::s_jump, 1 );
            cycle->Act( &gCycle::s_jump, 0 );
        }
        break;
    case DriftLeft:
    case DriftRight:
        cycle->Act( &gCycle::s_drift, 1 );
        cycle->Turn( action == DriftLeft ? -1 : 1 );
        cycle->Act( &gCycle::s_drift, 0 );
        break;
    default:
        break;
    }
}

void gObserve::Observe( gCycle * cycle, REAL time, Result & result )
{
    int n = 0;
    auto put = [&]( REAL x ){ if ( n < Size ) result.values[ n++ ] = static_cast< float >( x ); };

    eTerrain const & terrain = eTerrain::Current();
    eCoord pos = cycle->Position();
    eCoord dir = cycle->Direction();
    REAL norm = dir.Norm();
    dir = norm > 0 ? dir * ( 1 / norm ) : eCoord( 1, 0 );
    eCoord left = dir.Turn( 0, 1 ); // counterclockwise is left
    REAL z = cycle->Z3D();

    // rays, following the terrain
    static gPath3D paths[ Rays ];
    for ( int i = 0; i < Rays; ++i )
    {
        REAL angle = 2 * M_PI * i / Rays;
        eCoord rayDir = dir.Turn( eCoord( cos( angle ), sin( angle ) ) );
        cycle->PathProfile3D( rayDir, RayRange, paths[i] );

        gPathSensor3D sensor( cycle, pos, rayDir, paths[i] );
        sensor.detect( RayRange );
        REAL hit = sensor.ehit ? sensor.hit : RayRange;
        char type = sensor.ehit ? RayType( sensor.type ) : '-';
        if ( paths[i].voidAt >= 0 && paths[i].voidAt < hit )
        {
            hit = paths[i].voidAt;
            type = 'v';
        }
        hit = Clamp( hit, 0, RayRange );
        result.rayDistance[i] = hit;
        result.rayType[i] = type;
        put( hit / RayRange );
        put( type == 'e' ? 1 : 0 );
    }
    terrain.SetTime( time );

    // floor probes
    int const step = Rays / Probes;
    for ( int k = 0; k < Probes; ++k )
    {
        gPath3D const & path = paths[ k * step ];
        for ( REAL distance: { ProbeNear, ProbeFar } )
        {
            if ( path.voidAt >= 0 && path.voidAt <= distance )
            {
                put( -1 );
            }
            else
            {
                put( Clamp( ( path.ZAt( distance ) - z ) / 10, REAL( -.95 ), REAL( .95 ) ) );
            }
        }
    }

    // ceiling probes
    for ( int k = 0; k < Probes; ++k )
    {
        gPath3D const & path = paths[ k * step ];
        put( Headroom( terrain, pos + path.dir * ProbeNear, path.ZAt( ProbeNear ) ) );
    }

    // the cycle itself
    REAL base = gCycleMovement::BaseSpeed3D();
    put( base > 0 ? Clamp( cycle->Speed() / ( 3 * base ), 0, 1 ) : 0 );
    put( Clamp( z / 10, -1, 1 ) );
    put( sg_rubberCycle > 0 ? Clamp( cycle->GetRubber() / sg_rubberCycle, 0, 1 ) : 0 );
    put( cycle->GetBraking() ? 1 : 0 );
    put( Clamp( cycle->GetBrakingReservoir(), 0, 1 ) );
    put( Clamp( cycle->NitroFraction3D(), 0, 1 ) );
    put( cycle->Airborne3D() ? 1 : 0 );
    put( cycle->Drifting3D() ? 1 : 0 );
    put( cycle->Inverted3D() ? 1 : 0 );
    put( cycle->InvertSeconds3D() > 0 ? Clamp( cycle->InvertLeft3D() / cycle->InvertSeconds3D(), 0, 1 ) : 0 );
    put( Clamp( ( paths[0].ZAt( 2 ) - paths[0].ZAt( 0 ) ) / 2, -1, 1 ) );
    put( Headroom( terrain, pos, z ) );

    // traps
    put( Trap( terrain, pos, z, time ) );
    put( Trap( terrain, pos + dir * ProbeNear, paths[0].ZAt( ProbeNear ), time ) );

    // the nearest special piece of track ahead, at about the cycle's height
    {
        int best = -1;
        REAL bestDistance = PieceRange;
        for ( int i = terrain.ZoneCount() - 1; i >= 0; --i )
        {
            eTerrainZone const & zone = terrain.Zone( i );
            if ( zone.kind > eTerrainZone::Invert )
            {
                continue; // the network never saw those
            }
            eCoord middle = zone.Middle();
            eCoord to = middle - pos;
            REAL distance = to.Norm();
            if ( distance < bestDistance && eCoord::F( to, dir ) > -5 && fabs( zone.area.PlaneHeight( middle ) - z ) < 2 )
            {
                best = i;
                bestDistance = distance;
            }
        }
        if ( best >= 0 )
        {
            eTerrainZone const & zone = terrain.Zone( best );
            eCoord to = zone.Middle() - pos;
            put( zone.kind == eTerrainZone::Boost ? 1 : 0 );
            put( zone.kind == eTerrainZone::Launch ? 1 : 0 );
            put( zone.kind == eTerrainZone::Invert ? 1 : 0 );
            put( Clamp( eCoord::F( to, dir ) / PieceRange, -1, 1 ) );
            put( Clamp( eCoord::F( to, left ) / PieceRange, -1, 1 ) );
            put( zone.dir.Norm() > 0 ? Clamp( eCoord::F( zone.dir, dir ), -1, 1 ) : 1 ); // a gravity pad works every way
            bool boost = zone.kind == eTerrainZone::Boost;
            put( boost && zone.OnAt( time ) ? 1 : 0 );
            put( boost && zone.period > 0 ? Clamp( zone.TimeToSwitch( time ) / zone.period, 0, 1 ) : 0 );
        }
        else
        {
            for ( int i = 0; i < PieceValues; ++i )
            {
                put( 0 );
            }
        }
    }

    // the nearest enemies, and who is still alive
    {
        gCycle * nearest[ Enemies ] = {};
        REAL nearestDistance[ Enemies ];
        for ( int i = 0; i < Enemies; ++i )
        {
            nearestDistance[i] = 1E+30;
        }
        int allies = 0, enemies = 0;
        result.enemyDistance = 1E+30;
        ePlayerNetID * me = cycle->Player();
        for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
        {
            gCycle * other = dynamic_cast< gCycle * >( se_PlayerNetIDs( i )->Object() );
            if ( !other || other == cycle || !other->Alive() )
            {
                continue;
            }
            if ( !sg_IsEnemy3D( cycle, other ) )
            {
                if ( me && other->Player() && other->Player()->CurrentTeam() == me->CurrentTeam() )
                {
                    ++allies;
                }
                continue;
            }
            ++enemies;
            eCoord to = other->Position() - pos;
            REAL dz = other->Z3D() - z;
            REAL distance = sqrt( to.NormSquared() + dz * dz );
            if ( fabs( dz ) < 2 && to.Norm() < result.enemyDistance )
            {
                result.enemyDistance = to.Norm();  // on about the same deck (decks are 3 apart)
            }
            for ( int k = 0; k < Enemies; ++k )
            {
                if ( distance < nearestDistance[k] )
                {
                    for ( int m = Enemies - 1; m > k; --m )
                    {
                        nearest[m] = nearest[m - 1];
                        nearestDistance[m] = nearestDistance[m - 1];
                    }
                    nearest[k] = other;
                    nearestDistance[k] = distance;
                    break;
                }
            }
        }
        for ( int k = 0; k < Enemies; ++k )
        {
            gCycle * other = nearest[k];
            if ( !other )
            {
                for ( int i = 0; i < EnemyValues; ++i )
                {
                    put( 0 );
                }
                continue;
            }
            eCoord to = other->Position() - pos;
            eCoord heading = other->Direction();
            REAL h = heading.Norm();
            heading = h > 0 ? heading * ( 1 / h ) : heading;
            put( 1 );
            put( Clamp( eCoord::F( to, dir ) / RayRange, -1, 1 ) );
            put( Clamp( eCoord::F( to, left ) / RayRange, -1, 1 ) );
            put( Clamp( ( other->Z3D() - z ) / 10, -1, 1 ) );
            put( Clamp( eCoord::F( heading, dir ), -1, 1 ) );
            put( Clamp( eCoord::F( heading, left ), -1, 1 ) );
        }
        put( Clamp( allies / REAL( 8 ), 0, 1 ) );
        put( Clamp( enemies / REAL( 8 ), 0, 1 ) );
    }

    tASSERT( n == Size );
    while ( n < Size )
    {
        result.values[ n++ ] = 0;
    }
}

// ------------------------------------------------------------------ console

void gObserve::Describe( gCycle * cycle, REAL time, std::ostream & out )
{
    Result r;
    Observe( cycle, time, r );
    char buf[160];

    std::snprintf( buf, sizeof( buf ), "Lo que ve tu moto a los %.1f s (%d numeros para el bot):\n", time, Size );
    out << buf;

    // rays, in map units: 0 ahead, 4 left, 8 behind, 12 right
    out << "Rayos (distancia y tipo: e rival, c companero, p tuya, b borde, v vacio, - nada):\n";
    for ( int row = 0; row < 4; ++row )
    {
        std::string line = " ";
        for ( int i = row * 4; i < row * 4 + 4; ++i )
        {
            std::snprintf( buf, sizeof( buf ), " %2d:%6.1f %c", i, r.rayDistance[i], r.rayType[i] );
            line += buf;
        }
        out << line << '\n';
    }

    int index = RayValues;
    out << "Suelo a 10 y a 30 (cuanto sube o baja, /10; -1 vacio):\n";
    for ( int k = 0; k < Probes; ++k, index += 2 )
    {
        std::snprintf( buf, sizeof( buf ), "  %-13s %+5.2f %+5.2f\n", s_probeDir[k], r.values[index], r.values[index + 1] );
        out << buf;
    }

    out << "Techo a 10 (altura libre /10; 1 nada encima):";
    for ( int k = 0; k < Probes; ++k, ++index )
    {
        std::snprintf( buf, sizeof( buf ), " %.2f", r.values[index] );
        out << buf;
    }
    out << '\n';

    // everything else: name = value
    std::string line;
    for ( ; index < Size; ++index )
    {
        std::snprintf( buf, sizeof( buf ), "%s=%.2f  ", Name( index ), r.values[index] );
        if ( line.size() + std::string( buf ).size() > 78 )
        {
            out << " " << line << '\n';
            line.clear();
        }
        line += buf;
    }
    if ( !line.empty() )
    {
        out << " " << line << '\n';
    }
}

// OBSERVE_3D: prints what the cycle of the local player sees right now
static void sg_Observe3D( std::istream & )
{
    for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
    {
        ePlayerNetID * player = se_PlayerNetIDs( i );
        if ( !player || !player->IsHuman() || player->Owner() != sn_myNetID )
        {
            continue;
        }
        gCycle * cycle = dynamic_cast< gCycle * >( player->Object() );
        if ( cycle && cycle->Alive() )
        {
            std::ostringstream text;
            gObserve::Describe( cycle, cycle->LastTime(), text );
            con << text.str();
            return;
        }
    }
    con << "OBSERVE_3D: no hay una moto tuya viva en este momento.\n";
}

static tConfItemFunc sg_observe3DConf( "OBSERVE_3D", sg_Observe3D );
