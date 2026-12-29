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

#ifndef ArmageTron_AIBASE_H
#define ArmageTron_AIBASE_H

#include "rSDL.h"

#include "eTimer.h"
#include "ePath.h"
#include "ePlayer.h"
#include "eTeam.h"
#include "gCycle.h"
#include "tList.h"
#include "tRandom.h"
#include "nObserver.h"

class gSensor;
class gAISensor;
class gAILog;
class gAICharacter;

namespace Game{ class AIPlayerSync; class AITeamSync; }

typedef enum
{ AI_SURVIVE = 0,   // just try to stay alive
  AI_TRACE,         // trace a wall
  AI_PATH,          // follow a path to a target
  AI_CLOSECOMBAT,   // try to frag a nearby opponent
  AI_PATH_GIVEN,    // follow a predetermined path to a target, abort if danger looms
  AI_PATH_MINDLESS  // follow a path to a target mindlessly without caring whether it's suicide
}
gAI_STATE;

class gSimpleAI
{
public:
    gSimpleAI()
    {
    }

    // do the thinking
    inline REAL Think()
    {
        return DoThink();
    }

    virtual ~gSimpleAI();

    gCycle * Object(){ return object_; }
    void SetObject( gCycle * cycle ){ object_ = cycle; }
protected:
    virtual REAL DoThink() = 0;
private:
    tJUST_CONTROLLED_PTR< gCycle > object_;
};

class gSimpleAIFactory: public tListItem< gSimpleAIFactory >
{
public:
    gSimpleAI * Create( gCycle * object ) const;
    static gSimpleAIFactory * Get();
    static void Set( gSimpleAIFactory * factory );
protected:
    virtual gSimpleAI * DoCreate() const = 0;
private:
    static gSimpleAIFactory *factory_;
};

class gAIPlayer: public ePlayerNetID{
    friend class gAITeam;

    tReproducibleRandomizer randomizer_;
protected:
    gSimpleAI *simpleAI_;
    gAICharacter*           character; // our specification of abilities

    // for all offensive modes:
    nObserverPtr< gCycle >    target;  // the current victim

    // for pathfinding mode:
    ePath                   path;    // last found path to the victim
    REAL lastPath;                   // when was the last time we did a pathsearch?

    // for trace mode:
    int  traceSide;
    REAL lastChangeAttempt;
    REAL lazySideChange;

    // state management:
    gAI_STATE state;             // the current mode of operation
    REAL      nextStateChange;   // when is the operation mode allowed to change?

    bool emergency;              // tell if an emergency is present
    int  triesLeft;              // number of tries left before we die

    REAL freeSide;               // number that tells which side is probably free for evasive actions

    // basic thinking:
    REAL lastTime;
    REAL nextTime;

    REAL concentration;

    // 3D fork: driven from outside (the training mode of the server): no thinking, no dodging
    bool external3d_ = false;

    // 3D fork, phase 5: game time of the next decision of the trained network
    REAL brainNext3d_ = -1E10;

    // 3D fork, phase 5: whether the network has the cycle (set once it decides), and in the
    // hybrid until when it keeps it
    bool brainActive3d_ = false;
    REAL brainUntil3d_ = -1E10;

    // 3D fork: game times of the next look for holes ahead and of the next thought about the
    // power of its side (gSide3D)
    REAL nextHole3d_ = -1E10;
    REAL nextPower3d_ = -1E10;

    // 3D fork: game time of the next look at the floors of the city, and the last cell a
    // decision was made for
    REAL nextFloor3d_ = -1E10;
    int floorCell3d_ = -1;

    void DodgeHole3D( REAL time );  //!< turns away, or jumps, right before a hole in the floor
    void UsePower3D( REAL time );   //!< uses the power of its side when that helps
    void RideCity3D( REAL time );   //!< takes ramps to the upper floors, and stays up there

    // 3D fork: after a rival it saw (AI_CHASE_3D)
    enum { Calm, Follow, Pass } chaseState3d_ = Calm;
    nObserverPtr< gCycle > chased3d_;       //!< whom
    bool chaseClose3d_ = false;             //!< caught up
    bool chaseTold3d_ = false;              //!< the player knows
    REAL chaseUntil3d_ = -1E10;             //!< game time that part ends
    REAL nextChase3d_ = -1E10;              //!< of the next look, or the next step of a chase
    bool Chase3D( REAL time );              //!< catches up with a rival, rides along, passes and cuts in; true while it steers
    void EndChase3D( REAL time, REAL pause ); //!< back to normal, for at least that long

    // 3D fork: rivals crash because of somebody, not on their own (AI_NERVE_3D)
    REAL nerve3d_ = 0;                      //!< 0 calm to 1: an enemy is close, or closes the way
    REAL stare3d_ = 0;                      //!< 0 to 1: for how long it has looked at nothing but the one it chases
    bool alone3d_ = false;                  //!< nobody around: rides without silly mistakes
    bool facing3d_ = false;                 //!< the wall ahead was thought about
    bool nerveTold3d_ = false;              //!< the player knows
    REAL nextMood3d_ = -1E10;               //!< game time of the next look around
    REAL nextRoam3d_ = -1E10;               //!< of the next look for a wall ahead, when alone
    REAL nextLook3d_ = -1E10;               //!< of the next one whether the way leads anywhere
    REAL nextCut3d_ = -1E10;                //!< before that, one more wall right ahead is no surprise
    REAL blindUntil3d_ = -1E10;             //!< reacts to nothing until then
    void Roam3D( REAL time );               //!< alone: keeps out of its own traps
    void Mood3D( REAL time );               //!< how it feels, and whether it sees the next wall in time

    // log
    gAILog* log;

    //  gCycle * Cycle(){return object;}

    // set trace side:
    void SetTraceSide(int side);

    // state change:
    void SwitchToState(gAI_STATE nextState, REAL minTime=10);

    // data structure common to thinking functions
public:
    struct ThinkDataBase
    {
        int turn;                                   // direction to turn to
        REAL thinkAgain;                            // when to think again

        ThinkDataBase()
                : turn(0), thinkAgain(0)
        {
        }
    };

    gAI_STATE GetState() const { return state; }      // the current mode of operation
protected:
struct ThinkData : public ThinkDataBase
    {
        gAISensor const & front;                    // sensors cast by upper level function
        gAISensor const & left;
        gAISensor const & right;

        ThinkData( gAISensor const & a_front, gAISensor const & a_left, gAISensor const & a_right )
                : front(a_front), left( a_left ), right( a_right )
        {
        }
    };

    // state update functions:
    virtual void ThinkSurvive( ThinkData & data );
    virtual void ThinkTrace( ThinkData & data );
    virtual void ThinkPath( ThinkData & data );
    virtual void ThinkPathGiven( ThinkData & data, bool emergency = false );
    virtual void ThinkCloseCombat( ThinkData & data );

    // emergency functions:
    virtual bool EmergencySurvive( ThinkData & data, int enemyEvade = -1, int preferedSide = 0);
    virtual void EmergencyTrace( ThinkData & data );
    virtual void EmergencyPath( ThinkData & data );
    virtual void EmergencyCloseCombat( ThinkData & data );

    // acting on gathered data
    virtual void ActOnData( ThinkData & data );
    virtual void ActOnData( ThinkDataBase & data );
public:
    gAICharacter* Character() const {return character;}

    //	virtual void AddRef();
    //	virtual void Release();

    gAIPlayer();
    ~gAIPlayer();

    static void ClearAll(); //!< remove all AI players

    // add a coordinate to the path, switch to path follow mode IN REVERSE ORDER
    void AddToPath( eCoord const & target, bool mindless = false );

    // called whenever cylce a drives close to the wall of cylce b.
    // directions: aDir tells whether the wall is to the left (-1) or right(1)
    // of a
    // bDir tells the direction the wall of b is going (-1: to the left, 1:...)
    // bDist is the distance of b's wall to its start.
    static void CycleBlocksWay(const gCycleMovement *a, const gCycleMovement *b,
                               int aDir, int bDir, REAL bDist, int winding);

    // called whenever a cylce blocks the rim wall.
    static void CycleBlocksRim(const gCycleMovement *a, int aDir);

    // called whenever a hole is ripped in a's wall at distance aDist.
    static void BreakWall(const gCycleMovement *a, REAL aDist);

    static void ConfigureAIs();  // ai configuration menu

    static void SetNumberOfAIs(int num, int minPlayers, int iq, int tries=3); // make sure this many AI players are in the game (with approximately the given IQ)

    void ClearTarget(){target=NULL;}

    virtual void ControlObject(eNetGameObject *c){ ePlayerNetID::ControlObject( c ); simpleAI_ = NULL; }
    virtual void ClearObject(){ ePlayerNetID::ClearObject(); simpleAI_ = NULL; }

    // do some thinking. Return value: time to think again
    virtual REAL Think();

    bool Alive(){
        return bool(Object()) && Object()->Alive();
    }

    virtual bool IsHuman() const { return false; }

    gCycle* Object()
    {
        eGameObject* go = ePlayerNetID::Object();
        if ( !go )
        {
            return NULL;
        }
        else
        {
            tASSERT(dynamic_cast<gCycle*>(go));
            return static_cast<gCycle*>(go);
        }
    }

    void Timestep(REAL time);

    // 3D fork: the training mode of the server drives this player's cycle; the AI then
    // neither thinks nor dodges at the last moment, and the cycle neither drifts nor
    // jumps on its own
    static bool & Chases3D();               //!< 3D fork: AI_CHASE_3D
    static int & Nerves3D();                //!< 3D fork: AI_NERVE_3D
    bool Blind3D( REAL time ) const { return time < blindUntil3d_; } //!< 3D fork: too nervous, or staring at somebody: does nothing
    void SetExternal3D( bool external ) { external3d_ = external; }
    bool External3D() const { return external3d_; }
    //! true for an AI player the classic AI does not drive right now: from outside (training) or
    //! by the trained network (AI_BRAIN_3D, phase 5; in the hybrid, only while the network has the
    //! cycle). Its cycle then neither drifts nor jumps on its own.
    static bool IsExternal3D( ePlayerNetID const * player );

    // 3D fork, phase 5: true while the trained network has this player's cycle
    bool BrainInControl3D() const;

    // 3D fork, phase 5: one step of the trained network driving this player's cycle; it
    // decides every AI_BRAIN_STEP_3D game seconds, like the training. In the hybrid
    // (AI_BRAIN_3D 2) it also decides who drives; returns true when the network drove this
    // step, false when the classic AI should think
    bool BrainTimestep3D( REAL time );

    // 3D fork, phase 5: the network gives the cycle back to the classic AI, which starts over
    // from what it sees now
    void HandBack3D( REAL time );

    virtual void NewObject();                     // called when we control a new object
    virtual void RightBeforeDeath(int triesLeft); // is called right before the vehicle gets destroyed.

    virtual void Color( REAL&r, REAL&g, REAL&b ) const;

    //! creates a netobject form sync data
    gAIPlayer( Game::AIPlayerSync const & sync, nSenderInfo const & sender );
    //! reads incremental sync data. Returns false if sync was invalid or old.
    // bool ReadSync( Game::AIPlayerSync const & sync, nSenderInfo const & sender );
    //! writes sync data (and initialization data if flat is set)
    // void WriteSync( Game::AIPlayerSync & sync, bool init );
    //! returns the descriptor responsible for this class
    virtual nNetObjectDescriptorBase const & DoGetDescriptor() const;

    // don't accept syncs from client
    virtual bool AcceptClientSync() const	{
        return false;
    }
};

// the AI team
class gAITeam: public eTeam
{
public:
    gAITeam();

    //! creates a netobject form sync data
    gAITeam( Game::AITeamSync const & sync, nSenderInfo const & sender );
    //! reads incremental sync data. Returns false if sync was invalid or old.
    // bool ReadSync( Game::AITeamSync const & sync, nSenderInfo const & sender );
    //! writes sync data (and initialization data if flat is set)
    // void WriteSync( Game::AITeamSync & sync, bool init );
    //! returns the descriptor responsible for this class
    virtual nNetObjectDescriptorBase const & DoGetDescriptor() const;

    static void BalanceWithAIs(bool doBalance = balanceWithAIs);	// fill empty team positions with AI players
    static int rivalSize3D; //!< 3D fork: the same for the team without humans, if it is to have another size (0: the same)
    static int teamSize3D; //!< 3D fork, blue against red: fill every team with AIs up to this size (0: off)
    virtual bool PlayerMayJoin(const ePlayerNetID* player) const;	// may player join this team?

    virtual bool BalanceThisTeam() const { return false; } // care about this team when balancing teams
    virtual bool IsHuman() const { return false; } // does this team consist of humans?
};


#endif
