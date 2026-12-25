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

#include "gPlayLog.h"

#include "gCycle.h"
#include "gObserve.h"
#include "gAIBase.h"
#include "gGame.h"
#include "gArena.h"
#include "eTeam.h"
#include "eTerrain.h"
#include "ePlayer.h"
#include "eTimer.h"
#include "tConfiguration.h"
#include "tDirectories.h"
#include "tRecorder.h"
#include "tString.h"
#include "nNetwork.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

// log the local human players (also toggled in the preferences menu)
bool sg_playerLog = true;
static tConfItem< bool > sg_playerLogConf( "PLAYER_LOG", sg_playerLog );

// also log the AI players
static bool sg_playerLogBots = false;
static tSettingItem< bool > sg_playerLogBotsConf( "PLAYER_LOG_BOTS", sg_playerLogBots );

// seconds of game time between snapshots
static REAL sg_playerLogInterval = .1;
static tSettingItem< REAL > sg_playerLogIntervalConf( "PLAYER_LOG_INTERVAL", sg_playerLogInterval );

// version of the line format, raise it when fields change meaning
// 2: trampas, equipos, equipo, aliado
// 3: the rays come from gObserve (they follow the terrain; type v: void) and every
//    snapshot carries "obs", the list of numbers a bot sees
static const int sg_playerLogFormat = 3;

namespace
{
    // per cycle bookkeeping
    struct CycleState
    {
        REAL nextSnapshot = -1E+20;
        unsigned short braking = 0;
        REAL lastTime = -1E+20;
    };

    std::map< gCycle const *, CycleState > s_cycles;
    int s_round = 0;              // number of the current round in this session
    bool s_roundOpen = false;     // a round start was written, its end not yet
    bool s_roundPending = true;   // a new round started, its header is written with the first event
    int s_match = 1;              // number of the current match in this session
    std::string s_session;        // when this game session started (groups the matches)
    REAL s_roundLastTime = 0;     // last game time seen in the round
    std::ofstream s_file;         // the open diary file
    std::string s_fileDate;       // the date it is for
    int s_unflushed = 0;          // lines written since the last flush

    bool Enabled()
    {
        return ( sg_playerLog || sg_playerLogBots ) && !tRecorder::IsPlayingBack();
    }

    // JSON string with quotes
    std::string Quote( char const * text )
    {
        std::string out = "\"";
        for ( char const * c = text; c && *c; ++c )
        {
            unsigned char u = static_cast< unsigned char >( *c );
            switch ( *c )
            {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\t': out += "\\t";  break;
            default:
                if ( u < 0x20 )
                {
                    char buf[8];
                    std::snprintf( buf, sizeof( buf ), "\\u%04x", u );
                    out += buf;
                }
                else
                {
                    out += *c;
                }
            }
        }
        return out + "\"";
    }

    std::string Number( double value, int decimals = 3 )
    {
        if ( !std::isfinite( value ) )
        {
            return "null";
        }
        char buf[32];
        std::snprintf( buf, sizeof( buf ), "%.*f", decimals, value );
        return buf;
    }

    std::string Name( ePlayerNetID const * player )
    {
        return player ? Quote( player->GetUserName().c_str() ) : "null";
    }

    // writes one line to today's diary
    void Write( std::string const & line, bool flush = false )
    {
        std::string date( st_GetCurrentTime( "%Y-%m-%d" ) );
        if ( !s_file.is_open() || date != s_fileDate )
        {
            if ( s_file.is_open() )
            {
                s_file.close();
            }
            s_fileDate = date;
            std::string name = "partidas/" + date + ".jsonl";
            if ( !tDirectories::Var().Open( s_file, name.c_str(), std::ios::app ) )
            {
                return;
            }
        }
        s_file << line << '\n';
        if ( flush || ++s_unflushed >= 50 )
        {
            s_file.flush();
            s_unflushed = 0;
        }
    }

    // is this player a human playing on this computer?
    bool LocalHuman( ePlayerNetID const * player )
    {
        return player && player->IsHuman() && player->Owner() == sn_myNetID;
    }

    // is one of the local humans on this team?
    bool MyTeam( eTeam const * team )
    {
        if ( team )
        {
            for ( int i = team->NumPlayers() - 1; i >= 0; --i )
            {
                if ( LocalHuman( team->Player( i ) ) )
                {
                    return true;
                }
            }
        }
        return false;
    }

    // short name of the 3D arena preset
    std::string ArenaName()
    {
        int preset = sg_currentSettings ? sg_currentSettings->arena3D : 0;
        if ( preset <= 0 || preset >= gArena::Num3DPresets() )
        {
            return "configurada";
        }
        std::string text = gArena::Preset3DText( preset );
        std::string const head = "$game_menu_arena3d_", tail = "_text";
        if ( text.compare( 0, head.size(), head ) == 0 )
        {
            text = text.substr( head.size() );
        }
        if ( text.size() > tail.size() && text.compare( text.size() - tail.size(), tail.size(), tail ) == 0 )
        {
            text = text.substr( 0, text.size() - tail.size() );
        }
        return text;
    }

    void Snapshot( gCycle * cycle, REAL time )
    {
        std::ostringstream line;
        eCoord pos = cycle->Position();
        eCoord dir = cycle->Direction();
        REAL norm = dir.Norm();
        if ( norm > 0 )
        {
            dir = dir * ( 1 / norm );
        }

        line << "{\"t\":\"foto\",\"ronda\":" << s_round
             << ",\"jugador\":" << Name( cycle->Player() )
             << ",\"tiempo\":" << Number( time )
             << ",\"x\":" << Number( pos.x ) << ",\"y\":" << Number( pos.y )
             << ",\"z\":" << Number( cycle->Z3D() )
             << ",\"dx\":" << Number( dir.x, 4 ) << ",\"dy\":" << Number( dir.y, 4 )
             << ",\"vel\":" << Number( cycle->Speed() )
             << ",\"goma\":" << Number( cycle->GetRubber() )
             << ",\"freno\":" << ( cycle->GetBraking() ? 1 : 0 )
             << ",\"energia_freno\":" << Number( cycle->GetBrakingReservoir() )
             << ",\"nitro\":" << Number( cycle->NitroFraction3D() )
             << ",\"aire\":" << ( cycle->Airborne3D() ? 1 : 0 )
             << ",\"derrape\":" << ( cycle->Drifting3D() ? 1 : 0 );

        // what a bot would see (gObserve): the rays in map units and the whole list
        static gObserve::Result seen;
        gObserve::Observe( cycle, time, seen );
        std::string types;
        line << ",\"rayos\":[";
        for ( int i = 0; i < gObserve::Rays; ++i )
        {
            line << ( i ? "," : "" ) << Number( seen.rayDistance[i], 2 );
            types += seen.rayType[i];
        }
        line << "],\"tipos\":\"" << types << "\",\"obs\":[";
        for ( int i = 0; i < gObserve::Size; ++i )
        {
            line << ( i ? "," : "" ) << Number( seen.values[i] );
        }
        line << "]}";
        Write( line.str() );
    }
}

bool gPlayLog::Logs( gCycle const * cycle )
{
    if ( !cycle || !Enabled() )
    {
        return false;
    }
    ePlayerNetID const * player = cycle->Player();
    if ( !player )
    {
        return false;
    }
    if ( sg_playerLog && LocalHuman( player ) )
    {
        return true;
    }
    return sg_playerLogBots && dynamic_cast< gAIPlayer const * >( player );
}

// writes the header of the current round once its first event comes in, when
// all players have spawned (at the start of the round the AI players may not exist yet)
static void sg_EnsureRound()
{
    if ( !s_roundPending )
    {
        return;
    }
    s_roundPending = false;
    ++s_round;
    s_roundOpen = true;
    s_roundLastTime = 0;

    int bots = 0, humans = 0, teams = 0;
    std::string names;
    for ( int i = eTeam::teams.Len() - 1; i >= 0; --i )
    {
        teams += eTeam::teams( i )->NumPlayers() > 0 ? 1 : 0;
    }
    for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
    {
        ePlayerNetID const * player = se_PlayerNetIDs( i );
        if ( !player || !player->CurrentTeam() )
        {
            continue;
        }
        if ( dynamic_cast< gAIPlayer const * >( player ) )
        {
            ++bots;
        }
        else if ( player->IsHuman() )
        {
            ++humans;
            if ( LocalHuman( player ) )
            {
                names += ( names.empty() ? "" : "," ) + Name( player );
            }
        }
    }

    eTerrain const & terrain = eTerrain::Current();
    std::ostringstream line;
    if ( s_session.empty() )
    {
        s_session = st_GetCurrentTime( "%Y-%m-%d %H:%M:%S" ).c_str();
    }
    line << "{\"t\":\"ronda\",\"formato\":" << sg_playerLogFormat
         << ",\"sesion\":" << Quote( s_session.c_str() )
         << ",\"partida\":" << s_match
         << ",\"ronda\":" << s_round
         << ",\"fecha\":" << Quote( st_GetCurrentTime( "%Y-%m-%d %H:%M:%S" ).c_str() )
         << ",\"arena\":" << Quote( ArenaName().c_str() )
         << ",\"semilla\":" << gArena::Seed3D()
         << ",\"superficies\":" << terrain.SurfaceCount()
         << ",\"valles\":" << ( terrain.HasValleys() ? "true" : "false" )
         << ",\"trampas\":" << ( terrain.HasTraps() ? "true" : "false" )
         << ",\"equipos\":" << teams
         << ",\"bots\":" << bots << ",\"humanos\":" << humans
         << ",\"yo\":[" << names << "]"
         << ",\"salto\":" << ( sg_CycleJumpEnabled() ? "true" : "false" )
         << ",\"derrape\":" << ( sg_CycleDriftEnabled() ? "true" : "false" )
         << ",\"inercia\":" << ( sg_CycleSlopeEnabled() ? "true" : "false" )
         << ",\"intervalo\":" << Number( sg_playerLogInterval )
         << ",\"rayos\":" << gObserve::Rays
         << ",\"alcance_rayos\":" << Number( gObserve::RayRange, 1 )
         << ",\"obs\":" << gObserve::Size;
    // names of the numbers in "obs" and of the bots' actions, so the diary explains itself
    line << ",\"nombres_obs\":[";
    for ( int i = 0; i < gObserve::Size; ++i )
    {
        line << ( i ? "," : "" ) << Quote( gObserve::Name( i ) );
    }
    line << "],\"acciones\":[";
    for ( int i = 0; i < gObserve::ActionCount; ++i )
    {
        line << ( i ? "," : "" ) << Quote( gObserve::ActionName( i ) );
    }
    line << "]}";
    Write( line.str(), true );
}

void gPlayLog::MatchStart()
{
    // the first match of a session starts before any round was logged
    if ( s_round > 0 )
    {
        ++s_match;
    }
}

void gPlayLog::RoundStart()
{
    s_cycles.clear();

    if ( s_roundOpen && Enabled() )
    {
        // the previous round never got a result (quit, map change...)
        std::ostringstream line;
        line << "{\"t\":\"fin\",\"ronda\":" << s_round << ",\"tiempo\":" << Number( s_roundLastTime )
             << ",\"ganador\":null,\"gane\":null,\"cortada\":true}";
        Write( line.str(), true );
    }
    s_roundOpen = false;
    s_roundPending = true;
}

void gPlayLog::RoundEnd( eTeam const * winner, REAL time )
{
    if ( !Enabled() || !s_roundOpen )
    {
        return;
    }
    s_roundOpen = false;

    // did one of the local humans win?
    bool won = MyTeam( winner );

    std::ostringstream line;
    line << "{\"t\":\"fin\",\"ronda\":" << s_round << ",\"tiempo\":" << Number( time )
         << ",\"ganador\":" << ( winner ? Quote( winner->Name().c_str() ) : std::string( "null" ) )
         << ",\"gane\":" << ( won ? "true" : "false" ) << "}";
    Write( line.str(), true );
}

void gPlayLog::Step( gCycle * cycle )
{
    if ( !Logs( cycle ) || !cycle->Alive() )
    {
        return;
    }

    REAL time = cycle->LastTime();
    if ( time < 0 )
    {
        return; // countdown before the start
    }
    sg_EnsureRound();
    if ( time > s_roundLastTime )
    {
        s_roundLastTime = time;
    }

    CycleState & state = s_cycles[ cycle ];
    if ( time < state.lastTime )
    {
        state = CycleState(); // a new cycle at a reused address
    }
    state.lastTime = time;

    // brake changes
    unsigned short braking = cycle->GetBraking();
    if ( braking != state.braking )
    {
        state.braking = braking;
        std::ostringstream line;
        line << "{\"t\":\"freno\",\"ronda\":" << s_round << ",\"jugador\":" << Name( cycle->Player() )
             << ",\"tiempo\":" << Number( time ) << ",\"on\":" << ( braking ? 1 : 0 ) << "}";
        Write( line.str() );
    }

    if ( time >= state.nextSnapshot )
    {
        Snapshot( cycle, time );
        state.nextSnapshot = state.nextSnapshot + sg_playerLogInterval;
        if ( state.nextSnapshot < time )
        {
            state.nextSnapshot = time + sg_playerLogInterval;
        }
    }
}

void gPlayLog::Turn( gCycle const * cycle, REAL time, int dir, bool drift )
{
    if ( !Logs( cycle ) )
    {
        return;
    }
    sg_EnsureRound();
    eCoord pos = cycle->Position();
    std::ostringstream line;
    line << "{\"t\":\"giro\",\"ronda\":" << s_round << ",\"jugador\":" << Name( cycle->Player() )
         << ",\"tiempo\":" << Number( time ) << ",\"lado\":" << ( dir < 0 ? "\"izq\"" : "\"der\"" )
         << ",\"derrape\":" << ( drift ? 1 : 0 )
         << ",\"x\":" << Number( pos.x ) << ",\"y\":" << Number( pos.y ) << ",\"z\":" << Number( cycle->Z3D() )
         << ",\"vel\":" << Number( cycle->Speed() ) << "}";
    Write( line.str() );
}

void gPlayLog::Jump( gCycle const * cycle, REAL time )
{
    Power( cycle, time, 0 );
}

void gPlayLog::Power( gCycle const * cycle, REAL time, char const * power )
{
    if ( !Logs( cycle ) )
    {
        return;
    }
    sg_EnsureRound();
    eCoord pos = cycle->Position();
    std::ostringstream line;
    line << "{\"t\":\"" << ( power ? "poder" : "salto" ) << "\"";
    if ( power )
    {
        line << ",\"poder\":\"" << power << "\"";
    }
    line << ",\"ronda\":" << s_round << ",\"jugador\":" << Name( cycle->Player() )
         << ",\"tiempo\":" << Number( time )
         << ",\"x\":" << Number( pos.x ) << ",\"y\":" << Number( pos.y ) << ",\"z\":" << Number( cycle->Z3D() )
         << ",\"vel\":" << Number( cycle->Speed() ) << ",\"nitro\":" << Number( cycle->NitroFraction3D() ) << "}";
    Write( line.str() );
}

void gPlayLog::Death( gCycle const * cycle, REAL time, ePlayerNetID const * hunter )
{
    if ( !Logs( cycle ) )
    {
        return;
    }
    sg_EnsureRound();

    // place: how many cycles are still alive, this one included
    int alive = 0;
    for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
    {
        ePlayerNetID const * player = se_PlayerNetIDs( i );
        if ( player && player->Object() && player->Object()->Alive() )
        {
            ++alive;
        }
    }

    eCoord pos = cycle->Position();
    std::ostringstream line;
    line << "{\"t\":\"muerte\",\"ronda\":" << s_round << ",\"jugador\":" << Name( cycle->Player() )
         << ",\"tiempo\":" << Number( time )
         << ",\"x\":" << Number( pos.x ) << ",\"y\":" << Number( pos.y ) << ",\"z\":" << Number( cycle->Z3D() )
         << ",\"vel\":" << Number( cycle->Speed() ) << ",\"distancia\":" << Number( cycle->GetDistance(), 1 )
         << ",\"lugar\":" << alive
         << ",\"equipo\":" << ( cycle->Team() ? Quote( cycle->Team()->Name().c_str() ) : std::string( "null" ) )
         << ",\"aliado\":" << ( MyTeam( cycle->Team() ) ? "true" : "false" )
         << ",\"por\":" << ( hunter && hunter != cycle->Player() ? Name( hunter ) : std::string( "null" ) )
         << ",\"suicidio\":" << ( !hunter || hunter == cycle->Player() ? "true" : "false" ) << "}";
    Write( line.str(), true );
}
