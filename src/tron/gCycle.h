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

#ifndef ArmageTron_CYCLE_H
#define ArmageTron_CYCLE_H

//#define USE_HEADLIGHT

#include "gStuff.h"
//#include "rTexture.h"
//#include "rModel.h"
#include "eNetGameObject.h"
#include "tList.h"
#include "nObserver.h"
#include "rDisplayList.h"

#include "gCycleMovement.h"
#include "eTerrain.h"

class rModel;
class gTextureCycle;
class gSensor;
class gNetPlayerWall;
class gPlayerWall;
class eTempEdge;
class gJoystick;
class eSoundPlayer;
struct gPredictPositionData;
struct gPath3D;

// minimum time between two cycle turns
extern REAL sg_delayCycle;

// Render the headlight effect?
extern bool headlights;

// steering help
extern REAL sg_rubberCycle;

extern REAL sg_cycleInvulnerableTime;

namespace Game { class CycleSync; }

// this class set is responsible for remembering which walls are too
// close together to pass through safely. The AI uses this information,
// so the real declaration of gCylceMemoryEntry can be found in gAIBase.cpp.
class gCycleMemoryEntry;

class gCycleMemory{
    friend class gCycleMemoryEntry;

    tList<gCycleMemoryEntry>     memory;  // memory about other cylces

public:
    // memory functions: access the memory for a cylce
    gCycleMemoryEntry* Remember(const gCycle *cycle);
    int Len() const {return memory.Len();}
    gCycleMemoryEntry* operator() (int i)  const;
    gCycleMemoryEntry* Latest   (int side)  const;
    gCycleMemoryEntry* Earliest (int side)  const;

    void Clear();

    gCycleMemory();
    ~gCycleMemory();
};

// class used to extrapolate the movement of a lightcycle
class gCycleExtrapolator: public gCycleMovement
{
public:
    void CopyFrom( const gCycleMovement& other );							// copies relevant info from other cylce
    void CopyFrom( const SyncData& sync, const gCycle& other );	        	// copies relevant info from sync data and everything else from other cycle

    gCycleExtrapolator(eGrid *grid, const eCoord &pos,const eCoord &dir,ePlayerNetID *p=NULL,bool autodelete=1);
    virtual ~gCycleExtrapolator();

    // virtual gDestination* GetCurrentDestination() const;			// returns the current destination

    bool EdgeIsDangerous(const eWall *w, REAL time, REAL a) const override;

    ePassEdgeResult PassEdge(const eWall *w,REAL time,REAL a,int recursion=1) override;

    bool TimestepCore(REAL currentTime, bool calculateAcceleration = true ) override;

    // virtual bool DoTurn(int dir);

    REAL			  trueDistance_;										// distance predicted as best as we can
private:
    //! returns the descriptor responsible for this class
    nNetObjectDescriptorBase const & DoGetDescriptor() const override;

    // virtual REAL            DoGetDistanceSinceLastTurn  (                               ) const     ;   //!< returns the distance since the last turn

    const gCycleMovement* parent_;												// the cycle that is extrapolated
};

class gCycleChatBot;

#ifndef DEDICATED
class gCycleWallsDisplayListManager
{
    friend class gNetPlayerWall;

public:
    gCycleWallsDisplayListManager();
    ~gCycleWallsDisplayListManager();

    //! checks whether a wall at a certain distance can have a display list
    static bool CannotHaveList( REAL distance, gCycle const * cycle );

    //! renders all walls scheduled for display list usage
    void RenderAllWithDisplayList( eCamera const * camera, gCycle * cycle );

    //! render all walls in a list
    static void RenderAll( eCamera const * camera, gCycle * cycle, gNetPlayerWall * list );

    //! render all walls
    void RenderAll( eCamera const * camera, gCycle * cycle );
    bool Walls() const
    {
        return wallList_ || wallsWithDisplayList_;
    }

    void Clear( int inhibit = 0 )
    {
        displayList_.Clear( inhibit );
    }
private:
    gNetPlayerWall *                wallList_;                      //!< linked list of all walls
    gNetPlayerWall *                wallsWithDisplayList_;          //!< linked list of all walls with display list    
    rDisplayList                    displayList_;                   //!< combined display list
    REAL                            wallsWithDisplayListMinDistance_; //!< minimal distance of the walls with display list
    int                             wallsInDisplayList_;            //!< number of walls in the current display list
};
#endif

// a complete lightcycle
class gCycle: public gCycleMovement
{
    friend class gPlayerWall;
    friend class gNetPlayerWall;
    friend class gDestination;
    friend class gCycleWallRenderer;

    eSoundPlayer *engine; //!< engine sound

    REAL spawnTime_;    //!< time the cycle spawned at
    REAL lastTimeAnim;  //!< last time animation was simulated at

    REAL timeCameIntoView;

    friend class gCycleChatBot;
    std::unique_ptr< gCycleChatBot > chatBot_;

    bool dropWallRequested_; //!< flag indicating that someone requested a wall drop
public:
    eCoord            lastGoodPosition_;    // the location of the last known good position

    REAL skew,skewDot;						// leaning to the side

    bool 				mp; 				// use moviepack or not?

    rModel *body,*front,*rear,
    *customModel;

    gTextureCycle  *wheelTex,*bodyTex;
    gTextureCycle  *customTexture;

    eCoord rotationFrontWheel,rotationRearWheel; 	// wheel position (rotation)
    REAL   heightFrontWheel,heightRearWheel;  		// wheel (suspension)
public:
    //REAL	brakingReservoir; // reservoir for braking. 1 means full, 0 is empty

    static uActionPlayer s_brake;
    gCycleMemory memory;

    gRealColor color_;
    gRealColor trailColor_;

    // smooth corrections
    // pos is always the correct simulated position; the displayed position is calculated as pos + correctPosSmooth
    // and correctPosSmooth decays with time.
    eCoord correctPosSmooth;
    eCoord predictPosition_; //!< the best guess of where the cycle is at at display time

    // every frame, a bit of this variable is taken away and added to the step the cycle makes.
    REAL correctDistanceSmooth;

private:
    void TransferPositionCorrectionToDistanceCorrection();

#ifndef DEDICATED
    gCycleWallsDisplayListManager displayList_;                     //!< display list manager
#endif

    tCHECKED_PTR(gNetPlayerWall)	currentWall;                    //!< the wall that currenly is attached to the cycle
    tCHECKED_PTR(gNetPlayerWall)	lastWall;                       //!< the last wall that was attached to this cycle
    tCHECKED_PTR(gNetPlayerWall)	lastNetWall;                    //!< the last wall received over the network

    // for network prediction
    SyncData									lastSyncMessage_;	// the last sync message the cycle received
    tJUST_CONTROLLED_PTR<gCycleExtrapolator>	extrapolator_;		// the cycle copy used for extrapolation
    bool										resimulate_;		// flag indicating that a new extrapolation should be started

    void	ResetExtrapolator();							// resets the extrapolator to the last known state
    bool	Extrapolate( REAL dt );							// simulate the extrapolator at higher speed
    void	SyncFromExtrapolator();							// take over the extrapolator's data

    void OnNotifyNewDestination(gDestination *dest) override;   //!< called when a destination is successfully inserted into the destination list
    void OnDropTempWall( gPlayerWall * wall, eCoord const & position, eCoord const & direction ) override;   //!< called when another cycle grinds a wall; this cycle should then drop its current wall if the grinding is too close.

    //	unsigned short currentWallID;

    nTimeRolling nextSync, nextSyncOwner;
    mutable REAL lastSyncGameTime_;    //!< time of the last sync

    void MyInitAfterCreation();

    void SetCurrentWall(gNetPlayerWall *w);

    void PreparePredictPosition( gPredictPositionData & data ); //!< prepares CalculatePredictPosition() call, requesting a raycast to the front
    REAL CalculatePredictPosition( gPredictPositionData & data ); //!< Calculates predictPosition_
protected:
    virtual ~gCycle();

    void OnRemoveFromGame() override; // called when the cycle is physically removed from the game

    void OnRoundEnd() override; //!< called when the round ends

    // virtual REAL            DoGetDistanceSinceLastTurn  (                               ) const     ;   //!< returns the distance since the last turn
public:
    void Die ( REAL time ) override; //!< dies at the specified time
    void KillAt( const eCoord& pos );  //!< kill this cycle at the given position and take care of scoring

    int WindingNumber() const {return windingNumber_;}

    bool Vulnerable() const override; //!< returns whether the cycle can be killed

    // bool CanMakeTurn() const { return pendingTurns <= 0 && lastTime >= nextTurn; }

    void InitAfterCreation() override;
    gCycle(eGrid *grid, const eCoord &pos,const eCoord &dir,ePlayerNetID *p=NULL);

    static	void 	SetWallsStayUpDelay		( REAL delay );				//!< the time the cycle walls stay up ( negative values: they stay up forever )
    static	void 	SetWallsLength			( REAL length);				//!< the maximum total length of the walls
    static	void 	SetExplosionRadius		( REAL radius);				//!< the radius of the holes blewn in by an explosion

    static	REAL 	WallsStayUpDelay()	 { return wallsStayUpDelay;	}	//!< the time the cycle walls stay up ( negative values: they stay up forever )
    static	REAL	WallsLength()	 	 { return wallsLength;		}	//!< the default total length of the walls
    REAL	        MaxWallsLength() const;                             //!< the maximum total length of the walls (including max effect of rubber growth)
    REAL	        ThisWallsLength() const;                            //!< the maximum total length of this cycle's wall (including rubber shrink)
    REAL	        WallEndSpeed() const;                               //!< the speed the end of the trail is receeding with right now
    static	REAL	ExplosionRadius()	 { return explosionRadius;	}	//!< the radius of the holes blewn in by an explosion

    bool    IsMe( eGameObject const * other ) const;              //!< checks whether the passed pointer is logically identical with this cycle

    virtual void RequestSyncOwner(); //!< requests special syncs to the owner on important points (just passed an enemy trail end safely...)
    virtual void RequestSyncAll(); //!< requests special syncs to everyone on important points (just passed an enemy trail end safely...)

    virtual void SyncEnemy ( const eCoord& begWall );    //!< handle sync message for enemy cycles
    // virtual void SyncFriend( const eCoord& begWall );    //!< handle sync message for enemy cycles

    //! creates a netobject form sync data
    gCycle( Game::CycleSync const & sync, nSenderInfo const & sender );
    //! reads sync data, returns false if sync was old or otherwise invalid
    void ReadSync( Game::CycleSync const & sync, nSenderInfo const & sender );
    //! writes sync data (and initialization data if flag is set)
    void WriteSync( Game::CycleSync & sync, bool init ) const;
    //! returns true if sync message is new (and updates 


    void ReceiveControl(REAL time,uActionPlayer *Act,REAL x) override; 
    void PrintName(tString &s) const override;
    bool ActionOnQuit() override;

    //! returns the descriptor responsible for this class
    nNetObjectDescriptorBase const & DoGetDescriptor() const override;

    //! returns true if sync message is new (and updates 
    bool SyncIsNew( Game::CycleSync const & sync, nSenderInfo const & sender );

    bool Timestep(REAL currentTime) override;
    bool TimestepCore(REAL currentTime,bool calculateAcceleration = true) override;

    void CalculateAcceleration() override; //!< 3D fork: adds the pull of ramps (slope inertia)
    REAL SlopeAcceleration3D() const;      //!< 3D fork: acceleration from the ramp the cycle drives on
    REAL BoostAcceleration3D() const;      //!< 3D fork: acceleration from a boost strip the cycle drives on

    void InteractWith(eGameObject *target,REAL time,int recursion=1) override;

    bool EdgeIsDangerous(const eWall *w, REAL time, REAL a) const override;

    ePassEdgeResult PassEdge(const eWall *w,REAL time,REAL a,int recursion=1) override;

    REAL PathfindingModifier( const eWall *w ) const override;

    bool Act(uActionPlayer *Act,REAL x) override;

    bool DoTurn(int dir) override;
    void DropWall( bool buildNew=true );                                    //!< Drops the current wall and builds a new one

    // void Turbo(bool turbo);

    void Kill() override;

    const eTempEdge* Edge();
    const gPlayerWall* CurrentWall();
    // const gPlayerWall* LastWall();

#ifndef DEDICATED
    void Render(const eCamera *cam) override;
    void Render2D(tCoord scale) const override;

    virtual void RenderName( const eCamera *cam );

    bool RenderCockpitFixedBefore(bool primary=true) override;

    void SoundMix(Sint16 *dest,unsigned int len,
                  int viewer,REAL rvol,REAL lvol, REAL dopplerPitch) override;
#endif

    eCoord CamPos() const override;
    eCoord PredictPosition() const override;
    eCoord  CamTop() const override;
    eCoord CamDir() const override;
    eCoord Direction() const override;

    void RightBeforeDeath( int numTries ) override;
    bool Rescue3D() override;       //!< 3D fork: slips past the end of a wall or the corner of a building

    // 3D fork: vertical movement
    REAL Z3D() const { return z3d_; }                     //!< current height of the cycle base
    bool Airborne3D() const { return vertical_.airborne; } //!< true while flying
    bool Jump3D();                                         //!< start a jump if allowed; returns true on success
    static uActionPlayer s_jump;                           //!< jump action
    static uActionPlayer s_drift;                          //!< drift action (3D fork)
    static uActionPlayer s_boost;                          //!< speed for nitro, while it is held (3D fork)
    void SetChase3D( REAL speed );                         //!< bots after a rival: the speed to hold, 0: the usual one
    bool Mine3D() const;                                   //!< the player at this device rides it
    enum Slip { NoSlip, Nervous, Stared };                 //!< why a bot saw a wall too late
    void Slip3D( gCycle & because, Slip why );             //!< a bot just did, and whose work that is
    void SetMood3D( REAL nerve, REAL stare, gCycle * at ); //!< bots: how it feels, 0 to 1, and who is next to it
    REAL Nerve3D() const { return nerve3d_; }
    REAL Stare3D() const { return stare3d_; }
    gCycle const * StaresAt3D() const { return staresAt3d_; }
    static bool Tracing3D();                               //!< HEADLESS_TRACE
    bool Boosting3D() const { return boosting3d_; }        //!< true while nitro burns for speed
    bool Shielded3D() const { return shield3d_; }          //!< 3D fork: from a pad in the city
    bool Drifting3D() const { return drifting3d_; }        //!< true while cutting a corner diagonally
    REAL Nitro3D( REAL time ) const;                       //!< jump nitro available at the given time
    REAL NitroFraction3D() const;                          //!< jump nitro as a fraction of the full bar (0..1)
    bool SpendNitro3D( REAL cost );                        //!< pays with nitro; false if there is not enough
    void GrowWalls3D( REAL seconds );                      //!< makes the walls of this cycle too high to jump over for a while
    static REAL GrownWallHeight3D();                       //!< height of walls that have grown
    REAL WallHeight3D() const;                             //!< height of the walls of this cycle right now
    bool WallsGrown3D() const;                             //!< true while they are higher than usual
    REAL CamLift3D() const override;                       //!< how far the chase camera should rise (0..1)
    bool Inverted3D() const { return ceiling3d_ >= 0 || rising3d_; } //!< hanging under a deck, or falling up to one
    REAL InvertLeft3D() const;                             //!< seconds the cycle can still hang under the deck (0: not hanging)
    REAL InvertSeconds3D() const { return invertSeconds3d_; } //!< how long it could hang there in all
    REAL Roll3D() const;                                   //!< how far the cycle is turned over (0 upright, 1 upside down)
    REAL CamRush3D() const override;                       //!< how much faster than usual, for chase cameras
    REAL CamRoll3D() const override { return Alive() ? Roll3D() : 0; }
    REAL CamPivot3D() const override;
    REAL Base3D() const override { return z3d_; }          //!< height of the cycle base, for the display

    //! where a jump started now would go
    struct JumpPrediction3D
    {
        std::vector< eCoord > xy;  //!< points of the flight arc
        std::vector< REAL > z;     //!< and their heights
        eCoord landPos;            //!< where the cycle lands
        REAL landZ = 0;            //!< at what height
        REAL airTime = 0;          //!< seconds in the air
        REAL cost = 0;             //!< nitro the jump costs
        bool lower = false;        //!< lands lower than it took off (falls off a surface)
        bool hitsWall = false;     //!< a wall is in the way
        eCoord hitPos;             //!< where the wall is hit
        REAL hitZ = 0;             //!< at what height
        bool affordable = true;    //!< enough nitro
    };
    //! predicts a jump from the given position; checkWalls also looks for walls in the way (slower)
    void PredictJump3D( JumpPrediction3D & prediction, eCoord const & start, bool checkWalls ) const;
    //! the heights the cycle would have driving straight on from where it is along dir (unit
    //! length), up to range: it follows the terrain like the cycle does, up and down ramps and
    //! off edges down to what is below (for what the bots see, gObserve)
    void PathProfile3D( eCoord const & dir, REAL range, gPath3D & path ) const;

#ifdef POWERPAK_DEB
    virtual void PPDisplay();
#endif

    static 	void	PrivateSettings();									// initiate private setting items

    //	virtual void AddRef();
    //	virtual void Release();

private:
    static	REAL	wallsStayUpDelay;			//!< the time the cycle walls stay up ( negative values: they stay up forever )
    static	REAL	wallsLength;				//!< the maximum total length of the walls
    static	REAL	explosionRadius;			//!< the radius of the holes blewn in by an explosion
    gJoystick *     joystick_;                  //!< joystick control
protected:
    bool DoIsDestinationUsed(const gDestination *dest) const override; //!< returns whether the given destination is in active use
private:
    // 3D fork: vertical state
    eVerticalState vertical_;       //!< flight parabola, valid while airborne
    REAL z3d_ = 0;                  //!< current height of the cycle base
    bool fellIntoVoid3d_ = false;   //!< fell through an open hole and is to die
    bool diedInVoid3d_ = false;     //!< the death being processed is a fall into the void
    eCoord lastPos3d_;              //!< position at the last vertical update
    REAL lastTime3d_ = 1E+20;       //!< and its time
    int  support3d_ = -1;           //!< index of the supporting surface (-1: ground)
    REAL nextJump3d_ = -1E+20;      //!< earliest time of the next jump
    REAL nextFlightCheckpoint3d_ = 0; //!< next time a wall checkpoint is set while flying
    REAL nitro3d_ = 1E+20;          //!< jump nitro at nitroTime3d_ (clamped to the capacity)
    REAL nitroTime3d_ = 0;          //!< time nitro3d_ was valid
    REAL growStart3d_ = -1E+20;     //!< when the walls start to grow
    REAL growEnd3d_ = -1E+20;       //!< and when they are back to normal
    bool boosting3d_ = false;       //!< burning nitro for speed
    REAL boostTime3d_ = -1E+20;     //!< until when the nitro for that is paid
    REAL chase3d_ = 0;              //!< speed a chasing bot holds, 0: none
    REAL nerve3d_ = 0, stare3d_ = 0; //!< see SetMood3D
    nObserverPtr< gCycle > staresAt3d_;
    Slip slip3d_ = NoSlip;          //!< the last one, and when
    REAL slipAt3d_ = -1E10;
    REAL KeyBoost3D() const;        //!< acceleration from it, and the way back to normal speed after it
    void BurnNitro3D();             //!< pays for it
    REAL slipTime3d_ = -1E+20;      //!< when the cycle last slipped past a wall (see Rescue3D)
    int  slipSide3d_ = 0;           //!< to which side: 1 left, -1 right
    REAL Lean3D() const;            //!< degrees the cycle leans to the left after that
    bool shield3d_ = false;         //!< the next wall of a cycle breaks instead of this one
    void PadEffect3D( char const * message, REAL r, REAL g, REAL b ); //!< sparks, and a word for the player
    bool BreakWall3D();             //!< uses the shield, if a wall it can break is ahead
    REAL slopeTime3d_ = -1E+20;     //!< when the cycle was last on a slope
    bool SlopeTrick3D() const;      //!< braking on a slope or right after it: turns drift
    bool trickDrift3d_ = false;     //!< the drift that runs is one of those
    bool jumpHeld3d_ = false;       //!< the jump key is held down (aiming)
    bool jumpFlight3d_ = false;     //!< flying because of a jump (not a fall)
    bool driftHeld3d_ = false;      //!< the drift key is held down
    bool drifting3d_ = false;       //!< cutting a corner diagonally after a drift turn
    eCoord driftStart3d_;           //!< where the diagonal started
    eCoord driftFrom3d_;            //!< direction before the drift turn (for the look of the bike)
    eCoord driftTo3d_;              //!< direction after the drift (for the look of the bike)
    REAL driftSign3d_ = 0;          //!< which way the drift turns (+1/-1)
    REAL driftSparks3d_ = 0;        //!< time until the next drift spark
    REAL DriftProgress3D() const;   //!< how far along the diagonal the drift is (0..1)
    eCoord DriftLookDir3D() const;  //!< where the bike points while drifting: nose leads, tail swings out
    void FinishDrift3D();           //!< ends the diagonal: turns the rest of the way and boosts
    mutable REAL edgeTestZ3d_ = -1E+20; //!< height used for wall tests while predicting a jump (-1E+20: current height)
    friend class gJumpSensor3D;
    friend class gPathSensor3D;
    void RenderJumpPreview3D( const eCamera * cam );     //!< draws the predicted jump while aiming
    void UpdateVertical3D( REAL time ); //!< moves the cycle vertically after it moved on the plane
    // 3D fork: special pieces of track
    int  zone3d_ = -1;              //!< piece of track under the cycle (-1: none)
    int  ceiling3d_ = -1;           //!< surface the cycle hangs under, gravity turned around (-1: not hanging)
    bool rising3d_ = false;         //!< falling up to a deck, gravity turned around
    bool dropRequest3d_ = false;    //!< the player let go of the deck
    REAL invertUntil3d_ = 0;        //!< when the cycle lets go of the deck by itself
    REAL invertSeconds3d_ = 0;      //!< how long it could hang there in all
    REAL rollTime3d_ = -1E+20;      //!< when the cycle last started to turn over (for the look)
    bool rollUp3d_ = false;         //!< turning upside down (true) or back (false)
    REAL RollLinear3D() const;      //!< Roll3D before easing
    void StartRoll3D( bool up );    //!< starts turning over, from wherever the last turn got to
    void StartLaunch3D( REAL time, int zone ); //!< thrown by a launch pad
    void StartInvert3D( REAL time, int zone ); //!< gravity turns around: fall up to the deck above
    void LetGo3D( REAL time );      //!< lets go of the deck and falls down
    void Bend3D();                  //!< puts a kink into the current wall at the current position
public:
    void WriteVertical3D( Game::CycleSync & sync ) const; //!< writes the vertical state to a sync message
    void ReadVertical3D( Game::CycleSync const & sync );  //!< reads the vertical state from a sync message
};

//! true if jumping is enabled (3D fork)
bool sg_CycleJumpEnabled();

//! true if drifting is enabled (3D fork)
bool sg_CycleDriftEnabled();
//! switches drifting on or off for the coming rounds (3D fork, game menu)
void sg_ApplyCycleDrift( bool drift );

//! true if ramps speed you up going down and slow you down going up (3D fork)
bool sg_CycleSlopeEnabled();
//! switches slope inertia on or off for the coming rounds (3D fork, game menu)
void sg_ApplyCycleSlope( bool slope );

#ifndef DEDICATED
//! draws a cycle like the ones in the game, standing in the origin and facing along x (3D fork,
//! menus). wheels: how far it has rolled, in degrees times meters
void sg_RenderCycleModel3D( gRealColor const & color, REAL wheels );
#endif

// 3D fork: help to find the enemies. Far away, an arrow on the edge of the screen (or a mark
// over them while they are on it) and a wedge on a ring around your cycle; closer, only the
// wedge; very close, nothing: by then you see them.
//! true if other is alive and on another team than me
bool sg_IsEnemy3D( gCycle const * me, gCycle const * other );
//! how much of the arrow or mark to show for an enemy that far away (0..1)
REAL sg_EnemyArrowsAlpha3D( REAL distance );
//! how much of the ring wedge to show for an enemy that far away (0..1)
REAL sg_EnemyRingAlpha3D( REAL distance );

#endif

