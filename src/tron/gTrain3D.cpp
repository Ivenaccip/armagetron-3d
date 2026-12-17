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
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

***************************************************************************

*/

// 3D fork, bots phase 3: training mode of the dedicated server, see gTrain3D.h.
//
// The conversation over the socket strictly alternates: the server sends a STATE
// message, Python answers with an ACTIONS message, and so on. All numbers are 32 bit,
// little endian (as on x86).
//
// STATE (server -> Python):
//   header, 9 numbers:
//     uint32 magic 0x31443354 ("T3D1")
//     int32  version (1)
//     int32  agents       number of bots driven from Python (TRAIN_AGENTS)
//     int32  values       numbers per observation (gObserve::Size, 92)
//     int32  flags        bit 0: first step of a new round; bit 1: the round is over
//     int32  reason       why the round is over: 0 it is not, 1 the game ended it on its
//                         own (a cut, like 4; if it had already started the next round,
//                         the agents come as not alive and without a death),
//                         2 none of the agents is alive, 3 only one team is left,
//                         4 time limit (TRAIN_MAX_TIME; a cut, not a real end)
//     int32  round        rounds started so far (1 for the first)
//     int32  winner       team of the last cycles alive when the round is over, -1 if none
//     float  time         game time of the round, in seconds
//   then for each agent, 100 numbers:
//     int32  team         team number (-1: no bot in this place)
//     int32  alive        1 if its cycle is alive now
//     int32  died         1 if it died since the last step
//     int32  killedBy     who got the credit: the place of another agent, -1 nobody
//                         (suicide or the rim), -2 a bot of the usual AI
//     int32  kills        enemies it took out since the last step
//     int32  teamKills    team mates it took out since the last step
//     float  speed        current speed
//     float  distance     how far it drove since the last step
//     float  obs[values]  what it sees now (gObserve; zeros when dead)
//
// ACTIONS (Python -> server):
//     int32  command      0: go on, 1: stop the server
//     uint8  action[agents]  gObserve::Action for each agent (ignored when the round is over)
//
// After a STATE with "the round is over", the ACTIONS answer only lets the server go on;
// its next STATE is the first step of the next round.

#include "gTrain3D.h"

#include "gAIBase.h"
#include "gCycle.h"
#include "gObserve.h"
#include "ePlayer.h"
#include "eTeam.h"
#include "tConfiguration.h"
#include "tConsole.h"
#include "tSysTime.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#if defined( DEDICATED ) && !defined( WIN32 )
#define TRAIN3D_SOCKETS
#include <cerrno>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace
{
    // where to wait for Python (empty: no training mode)
    tString sg_trainSocket( "" );
    tSettingItem< tString > sg_trainSocketConf( "TRAIN_SOCKET", sg_trainSocket );

    // how many bots Python drives; they are taken team by team
    int sg_trainAgents = 3;
    tSettingItem< int > sg_trainAgentsConf( "TRAIN_AGENTS", sg_trainAgents );

    // game seconds between decisions
    REAL sg_trainStep = .1;
    tSettingItem< REAL > sg_trainStepConf( "TRAIN_STEP", sg_trainStep );

    // longest step of the virtual clock between two frames
    REAL sg_trainFrame = .05;
    tSettingItem< REAL > sg_trainFrameConf( "TRAIN_FRAME", sg_trainFrame );

    // rounds are cut after this many game seconds (0: never)
    REAL sg_trainMaxTime = 120;
    tSettingItem< REAL > sg_trainMaxTimeConf( "TRAIN_MAX_TIME", sg_trainMaxTime );

    // longest step of the virtual clock between rounds and during the countdown
    REAL sg_trainFrameIdle = .25;
    tSettingItem< REAL > sg_trainFrameIdleConf( "TRAIN_FRAME_IDLE", sg_trainFrameIdle );
}

#ifdef TRAIN3D_SOCKETS
namespace
{
    uint32_t const sg_magic = 0x31443354;
    int const sg_version = 1;
    int const sg_headerValues = 9;
    int const sg_agentValues = 8 + gObserve::Size;

    //! a place for one bot driven from Python
    struct Slot
    {
        ePlayerNetID * player = nullptr;
        void const * cycle = nullptr;  // the cycle it drove when the round started (only compared, never used)
        eCoord lastPos;
        bool wasAlive = false;
    };

    //! a death since the last step
    struct DeathRecord
    {
        ePlayerNetID const * prey;
        ePlayerNetID const * hunter;
    };

    int sg_fd = -1;                    // the connection to Python
    bool sg_inRound = false;           // a round is being played with Python
    bool sg_break = true;              // a pause between rounds was seen since the last round
    bool sg_firstStep = false;         // the next STATE is the first one of the round
    int sg_round = 0;                  // rounds started
    REAL sg_nextDecision = 0;          // game time of the next decision
    REAL sg_lastTime = 0;              // game time of the last frame of the round
    double sg_advance = .05;           // how far the virtual clock moves before the next frame
    std::vector< Slot > sg_slots;
    std::vector< DeathRecord > sg_deaths;

    //! is the player still in the game?
    bool sg_Present( ePlayerNetID const * player )
    {
        if ( !player )
        {
            return false;
        }
        for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
        {
            if ( se_PlayerNetIDs( i ) == player )
            {
                return true;
            }
        }
        return false;
    }

    gCycle * sg_Cycle( ePlayerNetID const * player )
    {
        if ( !sg_Present( player ) )
        {
            return nullptr;
        }
        return dynamic_cast< gCycle * >( player->Object() );
    }

    int sg_Team( ePlayerNetID const * player )
    {
        if ( !sg_Present( player ) || !player->CurrentTeam() )
        {
            return -1;
        }
        return player->CurrentTeam()->TeamID();
    }

    //! the place of a player among the agents, -1 if it is not one of them
    int sg_SlotOf( ePlayerNetID const * player )
    {
        for ( size_t i = 0; i < sg_slots.size(); ++i )
        {
            if ( player && sg_slots[i].player == player )
            {
                return static_cast< int >( i );
            }
        }
        return -1;
    }

    //! teams that still have a cycle alive
    std::vector< int > sg_TeamsAlive()
    {
        std::vector< int > teams;
        for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
        {
            ePlayerNetID * p = se_PlayerNetIDs( i );
            eNetGameObject * o = p->Object();
            if ( o && o->Alive() )
            {
                int team = p->CurrentTeam() ? p->CurrentTeam()->TeamID() : -1 - i;
                if ( std::find( teams.begin(), teams.end(), team ) == teams.end() )
                {
                    teams.push_back( team );
                }
            }
        }
        return teams;
    }

    // ---------------------------------------------------------------- the connection

    bool sg_WriteAll( void const * data, size_t size )
    {
        char const * p = static_cast< char const * >( data );
        while ( size > 0 )
        {
            ssize_t done = write( sg_fd, p, size );
            if ( done < 0 && errno == EINTR )
            {
                continue;
            }
            if ( done <= 0 )
            {
                return false;
            }
            p += done;
            size -= done;
        }
        return true;
    }

    bool sg_ReadAll( void * data, size_t size )
    {
        char * p = static_cast< char * >( data );
        while ( size > 0 )
        {
            ssize_t done = read( sg_fd, p, size );
            if ( done < 0 && errno == EINTR )
            {
                continue;
            }
            if ( done <= 0 )
            {
                return false;
            }
            p += done;
            size -= done;
        }
        return true;
    }

    void sg_Connect()
    {
        std::string path( sg_trainSocket.c_str() );
        sockaddr_un address;
        if ( path.size() >= sizeof( address.sun_path ) )
        {
            con << "TRAIN: the path in TRAIN_SOCKET is too long.\n";
            std::exit( 1 );
        }

        int listener = socket( AF_UNIX, SOCK_STREAM, 0 );
        if ( listener < 0 )
        {
            con << "TRAIN: could not create the socket.\n";
            std::exit( 1 );
        }
        unlink( path.c_str() );
        std::memset( &address, 0, sizeof( address ) );
        address.sun_family = AF_UNIX;
        std::strncpy( address.sun_path, path.c_str(), sizeof( address.sun_path ) - 1 );
        if ( bind( listener, reinterpret_cast< sockaddr * >( &address ), sizeof( address ) ) < 0 || listen( listener, 1 ) < 0 )
        {
            con << "TRAIN: could not open the socket " << path << ".\n";
            std::exit( 1 );
        }

        con << "TRAIN: waiting for Python on " << path << "\n";
        do
        {
            sg_fd = accept( listener, nullptr, nullptr );
        }
        while ( sg_fd < 0 && errno == EINTR );
        close( listener );
        unlink( path.c_str() );
        if ( sg_fd < 0 )
        {
            con << "TRAIN: the connection failed.\n";
            std::exit( 1 );
        }
        con << "TRAIN: Python connected, " << sg_trainAgents << " agents, a decision every " << sg_trainStep << " s.\n";

        // from now on, the server runs on the virtual clock
        tSetVirtualTime( true );
    }

    //! Python left or asked to stop: end the server
    void sg_Stop( char const * why )
    {
        con << "TRAIN: " << why << ", the server stops.\n";
        if ( sg_fd >= 0 )
        {
            close( sg_fd );
            sg_fd = -1;
        }
        std::exit( 0 );
    }

    // ---------------------------------------------------------------- rounds

    //! a round starts: take the bots Python drives, team by team
    void sg_SetupRound()
    {
        std::vector< gAIPlayer * > bots;
        for ( int i = 0; i < se_PlayerNetIDs.Len(); ++i )
        {
            gAIPlayer * ai = dynamic_cast< gAIPlayer * >( se_PlayerNetIDs( i ) );
            if ( !ai )
            {
                continue;
            }
            ai->SetExternal3D( false );
            eNetGameObject * o = ai->Object();
            if ( o && o->Alive() && dynamic_cast< gCycle * >( o ) )
            {
                bots.push_back( ai );
            }
        }
        std::stable_sort( bots.begin(), bots.end(), []( gAIPlayer const * a, gAIPlayer const * b )
        {
            return sg_Team( a ) < sg_Team( b );
        } );

        int agents = sg_trainAgents > 0 ? sg_trainAgents : 0;
        sg_slots.assign( agents, Slot() );
        for ( int i = 0; i < agents && i < static_cast< int >( bots.size() ); ++i )
        {
            Slot & slot = sg_slots[i];
            slot.player = bots[i];
            slot.cycle = sg_Cycle( bots[i] );
            bots[i]->SetExternal3D( true );
            slot.lastPos = bots[i]->Object()->Position();
            slot.wasAlive = true;
        }
        sg_deaths.clear();
    }

    //! the round is over for Python: end it in the game as well, the quick way
    void sg_EndRound()
    {
        for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
        {
            eNetGameObject * o = se_PlayerNetIDs( i )->Object();
            if ( o && o->Alive() )
            {
                o->Kill();
            }
        }
        sg_deaths.clear();
    }

    //! the game finished the round and started the next one between two frames, so we
    //! never saw it end: the clock went back (a new countdown) or the cycles are new ones
    bool sg_RoundChanged( REAL time )
    {
        if ( time + .01 < sg_lastTime )
        {
            return true;
        }
        for ( Slot const & slot : sg_slots )
        {
            if ( slot.player && slot.cycle && static_cast< void const * >( sg_Cycle( slot.player ) ) != slot.cycle )
            {
                return true;
            }
        }
        return false;
    }

    //! why the round should end now for Python (0: it goes on)
    int sg_EndReason( REAL time )
    {
        bool anyAgent = false;
        for ( Slot const & slot : sg_slots )
        {
            gCycle * cycle = sg_Cycle( slot.player );
            if ( cycle && cycle->Alive() )
            {
                anyAgent = true;
            }
        }
        if ( !anyAgent )
        {
            return 2;
        }
        if ( sg_TeamsAlive().size() <= 1 )
        {
            return 3;
        }
        if ( sg_trainMaxTime > 0 && time >= sg_trainMaxTime )
        {
            return 4;
        }
        return 0;
    }

    //! makes a cycle do what Python asked
    void sg_Apply( gCycle * cycle, int action )
    {
        if ( !cycle || !cycle->Alive() )
        {
            return;
        }
        cycle->Act( &gCycle::s_brake, action == gObserve::Brake ? 1 : 0 );
        switch ( action )
        {
        case gObserve::Left:
            cycle->Turn( -1 );
            break;
        case gObserve::Right:
            cycle->Turn( 1 );
            break;
        case gObserve::Jump:
            // press and release, as a player would (it also lets go of a deck upside down)
            cycle->Act( &gCycle::s_jump, 1 );
            cycle->Act( &gCycle::s_jump, 0 );
            break;
        case gObserve::DriftLeft:
        case gObserve::DriftRight:
            cycle->Act( &gCycle::s_drift, 1 );
            cycle->Turn( action == gObserve::DriftLeft ? -1 : 1 );
            cycle->Act( &gCycle::s_drift, 0 );
            break;
        default:
            break;
        }
    }

    void sg_PutInt( std::vector< char > & buffer, int32_t value )
    {
        char bytes[4];
        std::memcpy( bytes, &value, 4 );
        buffer.insert( buffer.end(), bytes, bytes + 4 );
    }

    void sg_PutFloat( std::vector< char > & buffer, float value )
    {
        char bytes[4];
        std::memcpy( bytes, &value, 4 );
        buffer.insert( buffer.end(), bytes, bytes + 4 );
    }

    //! sends the STATE message and reads the ACTIONS answer; applies them unless the round is over.
    //! gone: the round already changed under us; the cycles of the slots are gone, so every
    //! agent is reported as not alive, without a death (the round was cut, like at the time limit)
    void sg_Exchange( REAL time, int reason, bool gone = false )
    {
        int agents = static_cast< int >( sg_slots.size() );
        if ( gone )
        {
            sg_deaths.clear();
        }

        // what happened since the last step
        std::vector< int > died( agents, 0 ), killedBy( agents, -1 ), kills( agents, 0 ), teamKills( agents, 0 );
        for ( DeathRecord const & d : sg_deaths )
        {
            int prey = sg_SlotOf( d.prey );
            int hunter = d.hunter != d.prey ? sg_SlotOf( d.hunter ) : -1;
            if ( prey >= 0 )
            {
                died[prey] = 1;
                if ( hunter >= 0 )
                {
                    killedBy[prey] = hunter;
                }
                else if ( d.hunter && d.hunter != d.prey )
                {
                    killedBy[prey] = -2;
                }
            }
            if ( hunter >= 0 )
            {
                if ( sg_Team( d.hunter ) == sg_Team( d.prey ) )
                {
                    ++teamKills[hunter];
                }
                else
                {
                    ++kills[hunter];
                }
            }
        }
        sg_deaths.clear();

        int winner = -1;
        if ( reason && !gone )
        {
            std::vector< int > teams = sg_TeamsAlive();
            if ( teams.size() == 1 && teams[0] >= 0 )
            {
                winner = teams[0];
            }
        }

        std::vector< char > buffer;
        buffer.reserve( 4 * ( sg_headerValues + agents * sg_agentValues ) );
        sg_PutInt( buffer, static_cast< int32_t >( sg_magic ) );
        sg_PutInt( buffer, sg_version );
        sg_PutInt( buffer, agents );
        sg_PutInt( buffer, gObserve::Size );
        sg_PutInt( buffer, ( sg_firstStep ? 1 : 0 ) | ( reason ? 2 : 0 ) );
        sg_PutInt( buffer, reason );
        sg_PutInt( buffer, sg_round );
        sg_PutInt( buffer, winner );
        sg_PutFloat( buffer, time );
        sg_firstStep = false;

        gObserve::Result result;
        for ( int i = 0; i < agents; ++i )
        {
            Slot & slot = sg_slots[i];
            gCycle * cycle = gone ? nullptr : sg_Cycle( slot.player );
            bool alive = cycle && cycle->Alive();
            if ( slot.wasAlive && !alive && !gone )
            {
                died[i] = 1;
            }
            slot.wasAlive = alive;

            float distance = 0;
            if ( cycle )
            {
                eCoord pos = cycle->Position();
                distance = ( pos - slot.lastPos ).Norm();
                slot.lastPos = pos;
            }

            sg_PutInt( buffer, slot.player ? sg_Team( slot.player ) : -1 );
            sg_PutInt( buffer, alive ? 1 : 0 );
            sg_PutInt( buffer, died[i] );
            sg_PutInt( buffer, killedBy[i] );
            sg_PutInt( buffer, kills[i] );
            sg_PutInt( buffer, teamKills[i] );
            sg_PutFloat( buffer, alive ? cycle->Speed() : 0 );
            sg_PutFloat( buffer, distance );
            if ( alive )
            {
                gObserve::Observe( cycle, time, result );
                for ( int v = 0; v < gObserve::Size; ++v )
                {
                    sg_PutFloat( buffer, result.values[v] );
                }
            }
            else
            {
                for ( int v = 0; v < gObserve::Size; ++v )
                {
                    sg_PutFloat( buffer, 0 );
                }
            }
        }

        if ( !sg_WriteAll( buffer.data(), buffer.size() ) )
        {
            sg_Stop( "Python went away" );
        }

        // the answer
        int32_t command = 0;
        std::vector< unsigned char > actions( agents );
        if ( !sg_ReadAll( &command, 4 ) || ( agents > 0 && !sg_ReadAll( actions.data(), agents ) ) )
        {
            sg_Stop( "Python went away" );
        }
        if ( command == 1 )
        {
            sg_Stop( "Python asked to stop" );
        }
        if ( !reason )
        {
            for ( int i = 0; i < agents; ++i )
            {
                if ( actions[i] < gObserve::ActionCount )
                {
                    sg_Apply( sg_Cycle( sg_slots[i].player ), actions[i] );
                }
            }
        }
    }
}
#endif

bool gTrain3D::Active()
{
#ifdef TRAIN3D_SOCKETS
    return sg_trainSocket.Len() > 1;
#else
    return false;
#endif
}

void gTrain3D::BeforeFrame()
{
#ifdef TRAIN3D_SOCKETS
    if ( sg_fd < 0 )
    {
        sg_Connect();
    }
    tAdvanceVirtualTime( sg_advance );
#endif
}

void gTrain3D::AfterFrame( bool playing, REAL time )
{
#ifdef TRAIN3D_SOCKETS
    if ( sg_fd < 0 )
    {
        return;
    }
    REAL frame = sg_trainFrame > .001 ? sg_trainFrame : .001;
    REAL step = sg_trainStep > .001 ? sg_trainStep : .001;
    sg_advance = frame;

    // between rounds and during the countdown
    if ( !playing || time < 0 )
    {
        sg_break = true;
    }

    if ( !sg_inRound )
    {
        // wait for the next round to really start, in bigger steps; the countdown ends
        // right on game time 0, so the first decision comes before anything moves
        if ( !playing || time < 0 || !sg_break )
        {
            REAL idle = sg_trainFrameIdle > frame ? sg_trainFrameIdle : frame;
            sg_advance = playing && time < 0 ? std::min( idle, std::max( REAL( .001 ), -time ) ) : idle;
            return;
        }
        sg_SetupRound();
        sg_inRound = true;
        sg_break = false;
        sg_firstStep = true;
        ++sg_round;
        sg_nextDecision = time;
        sg_lastTime = time;
    }

    int reason = 0;
    bool gone = false;
    if ( !playing )
    {
        // the game ended the round on its own between two decisions
        reason = 1;
    }
    else if ( sg_RoundChanged( time ) )
    {
        // the game ended the round on its own and already started the next one (it can go
        // through all the states between rounds in a single frame): close the old round for
        // Python and wait for the new one, without touching its cycles
        reason = 1;
        gone = true;
    }
    else if ( time + 1E-4 < sg_nextDecision )
    {
        // not yet: land the next frame right on the decision
        sg_lastTime = time;
        sg_advance = std::min( frame, std::max( REAL( .001 ), sg_nextDecision - time ) );
        return;
    }
    else
    {
        reason = sg_EndReason( time );
    }

    sg_Exchange( gone ? sg_lastTime : time, reason, gone );
    if ( !gone )
    {
        sg_lastTime = time;
    }

    if ( reason )
    {
        if ( playing && !gone )
        {
            sg_EndRound();
        }
        if ( gone )
        {
            // the new round may already be past its countdown: take it as soon as it plays
            sg_break = true;
        }
        sg_inRound = false;
        return;
    }

    sg_nextDecision += step;
    if ( sg_nextDecision < time )
    {
        sg_nextDecision = time + step;
    }
    sg_advance = std::min( frame, std::max( REAL( .001 ), sg_nextDecision - time ) );
#else
    (void)playing;
    (void)time;
#endif
}

void gTrain3D::Death( ePlayerNetID const * prey, ePlayerNetID const * hunter )
{
#ifdef TRAIN3D_SOCKETS
    if ( sg_fd >= 0 && sg_inRound )
    {
        sg_deaths.push_back( DeathRecord{ prey, hunter } );
    }
#else
    (void)prey;
    (void)hunter;
#endif
}
