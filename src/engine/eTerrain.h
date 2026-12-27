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

#ifndef ArmageTron_TERRAIN_H
#define ArmageTron_TERRAIN_H

// Height model for the "2.5D" extension of the game (3D fork).
//
// The grid (eGrid) stays a planar 2D structure. Heights are evaluated on the
// side: every point of the arena has a base ground plane at z = 0, plus an
// optional list of raised planar surfaces (platforms, ramps, bridges). Walls
// and cycles occupy vertical intervals [base, base + height]; two objects can
// only collide when their projections cross AND their vertical intervals overlap.
//
// Surfaces are thin decks: something below a surface can drive underneath it.
// On a flat arena (no surfaces) gameplay is identical to the original game.
//
// Sunken surfaces (all corners at or below the ground, at least one below it)
// make valleys: inside their polygons the ground at z = 0 does not exist, the
// sunken surfaces replace it. A valley is a set of sunken surfaces that tile a
// hole in the ground, for example a floor and four ramps (a bowl).

#include "defs.h"
#include "eCoord.h"

#include <vector>
#include <string>

//! a raised planar surface: z = a * x + b * y + c inside a polygon
class eTerrainSurface
{
public:
    eTerrainSurface(): a_( 0 ), b_( 0 ), c_( 0 ), sunken_( false ) {}
    eTerrainSurface( std::vector< eCoord > const & polygon, REAL a, REAL b, REAL c );

    //! true if the projection of p lies inside the polygon (even-odd rule)
    bool Contains( eCoord const & p ) const;

    //! true if p lies inside the polygon or at most eps away from its border
    bool ContainsTolerant( eCoord const & p, REAL eps ) const;

    //! true if the surface lies below the ground (part of a valley)
    bool Sunken() const { return sunken_; }

    //! makes the surface a trap: every period seconds (shifted by phase) it opens for open seconds
    void SetTrap( REAL period, REAL open, REAL phase ) { period_ = period; open_ = open; phase_ = phase; }

    //! true if the surface opens from time to time
    bool IsTrap() const { return period_ > 0 && open_ > 0; }

    //! true for a trap in the ground itself: while open, there is a hole into the void
    bool IsHole() const { return IsTrap() && flat0_; }

    //! true if the trap is open at the given time (never for normal surfaces)
    bool OpenAt( REAL time ) const;

    //! seconds until the trap opens next (0 while it is open)
    REAL TimeToOpen( REAL time ) const;

    REAL Period() const { return period_; }
    REAL OpenTime() const { return open_; }
    REAL Phase() const { return phase_; }

    //! height of the surface plane at p (valid even outside the polygon)
    REAL PlaneHeight( eCoord const & p ) const { return a_ * p.x + b_ * p.y + c_; }

    //! rate of height change when moving along direction dir (per unit of dir)
    REAL Slope( eCoord const & dir ) const { return a_ * dir.x + b_ * dir.y; }

    //! parameters t in (0, 1] where the segment from p0 to p1 crosses the polygon boundary
    void Crossings( eCoord const & p0, eCoord const & p1, std::vector< REAL > & out ) const;

    std::vector< eCoord > const & Polygon() const { return polygon_; }

    REAL A() const { return a_; }
    REAL B() const { return b_; }
    REAL C() const { return c_; }

private:
    std::vector< eCoord > polygon_;
    REAL a_, b_, c_;
    bool sunken_;    //!< all corners at or below the ground, at least one below
    bool flat0_ = false; //!< all corners at the ground level
    REAL period_ = 0, open_ = 0, phase_ = 0; //!< trap timing
};

//! a special piece of track lying on the ground or on a surface (3D fork): it does
//! something to the cycles that drive over it, but carries nobody by itself
class eTerrainZone
{
public:
    enum Kind
    {
        Boost,   //!< speeds up cycles driving along dir while it is switched on
        Launch,  //!< throws cycles driving along dir onto a deck further ahead
        Invert,  //!< turns gravity around: cycles fall up and ride under the deck above
        Nitro,   //!< fills the nitro of the cycles up
        Shield   //!< the next wall of a cycle breaks instead of the cycle
    };

    Kind kind = Boost;
    eTerrainSurface area;      //!< where it lies (polygon and plane)
    eCoord dir;                //!< direction it works in, unit length (Invert: zero works in every direction)
    REAL period = 0, on = 0, phase = 0; //!< Boost: switched on for 'on' of every 'period' seconds, shifted by phase
    REAL distance = 0;         //!< Launch: how far ahead of the middle of the pad the cycles land
    REAL targetZ = 0;          //!< Launch: at what height they land
    REAL seconds = 0;          //!< Invert: how long cycles can ride under the deck

    //! true if the zone works at the given time (only boosts switch off)
    bool OnAt( REAL time ) const;

    //! seconds until a boost switches on or off next
    REAL TimeToSwitch( REAL time ) const;

    //! middle of the zone
    eCoord Middle() const;
};

//! a round piece of floor that is gone for some seconds (3D fork, a power of the
//! players): whoever drives over it falls to whatever is below, or into the void
struct eTerrainPit
{
    eCoord center;
    REAL radius = 0;
    REAL a = 0, b = 0, c = 0;   //!< plane of the floor it is in
    REAL open = 0, close = 0;   //!< game times
    int owner = -1;             //!< ID of the player who made it

    REAL PlaneHeight( eCoord const & p ) const { return a * p.x + b * p.y + c; }
};

//! collection of surfaces of the current arena
class eTerrain
{
public:
    //! the terrain of the current arena
    static eTerrain & Current();

    //! removes all raised surfaces; only the flat ground at z = 0 remains
    void Clear();

    //! adds a surface, returns its index
    int AddSurface( eTerrainSurface const & surface );

    //! number of raised surfaces
    int SurfaceCount() const { return static_cast< int >( surfaces_.size() ); }

    //! changes every time surfaces are added or removed (for caches)
    int Revision() const { return revision_; }

    //! access a surface
    eTerrainSurface const & Surface( int i ) const { return surfaces_[i]; }

    //! true if there are no raised surfaces (pure classic gameplay)
    bool IsFlat() const { return surfaces_.empty() && !verticalPlay_ && pits_.empty(); }

    //! true if some surfaces are sunken (the arena has valleys)
    bool HasValleys() const { return sunkenCount_ > 0; }

    //! true if p is inside a valley, where the ground at z = 0 does not exist
    bool InValley( eCoord const & p ) const;

    //! height of the ground level at p, ignoring raised decks: 0, or the valley surface
    REAL FloorHeight( eCoord const & p ) const;

    //! sets the game time trap surfaces are checked at (call before Support and friends)
    void SetTime( REAL time ) const { time_ = time; }

    //! true if some surfaces are traps
    bool HasTraps() const { return trapCount_ > 0; }

    //! true if p is over a hole in the ground that is open right now (SetTime)
    bool InOpenHole( eCoord const & p ) const;

    //! enables vertical play (jumps) even without raised surfaces
    void SetVerticalPlay( bool vertical ) { verticalPlay_ = vertical; }

    //! builds a surface from a polygon with a height for each corner. The plane is
    //! fitted through the first three corners that are not on a line.
    //! returns false if all corners are on a line.
    static bool MakeSurface( std::vector< eCoord > const & polygon, std::vector< REAL > const & heights, eTerrainSurface & out );

    //! parses a text description: surfaces separated by ';', corners as "x,y,z" separated by spaces or '/'.
    //! A surface may start with "!period,open,phase" to make it a trap that opens from time to time.
    //! A surface that starts with "@" is a special piece of track (eTerrainZone) instead:
    //! "@b,period,on,phase,dx,dy" a boost, "@l,dx,dy,distance,height" a launch pad,
    //! "@n" nitro, "@s" a shield,
    //! "@i,seconds,dx,dy" a pad that turns gravity around for cycles driving along dx,dy in under
    //! the deck above (distances in map units, multiplied by scale).
    //! x and y are multiplied by scale. Returns the number of surfaces added; errors are appended to errors.
    int AddSurfaces( std::string const & description, REAL scale, std::string & errors );

    //! height of the highest surface (or ground) whose projection contains p
    REAL HeightAt( eCoord const & p ) const;

    //! height of the highest surface (or ground) containing p that lies at or below z;
    //! this is where something falling down at p from height z lands
    REAL HeightBelow( eCoord const & p, REAL z ) const;

    //! like HeightBelow, but also returns the index of the supporting surface (-1: ground)
    REAL Support( eCoord const & p, REAL z, int & surface ) const;

    //! lowest surface height at p that lies strictly between zLow and zHigh,
    //! or a value >= zHigh if there is none (used to detect crashes into ledges)
    REAL LowestBetween( eCoord const & p, REAL zLow, REAL zHigh ) const;

    //! number of special pieces of track
    int ZoneCount() const { return static_cast< int >( zones_.size() ); }

    //! access a special piece of track
    eTerrainZone const & Zone( int i ) const { return zones_[i]; }

    //! adds a special piece of track
    void AddZone( eTerrainZone const & zone ) { zones_.push_back( zone ); ++revision_; }

    //! takes a round piece out of the floor (surface index, -1: ground) between two game times
    void AddPit( eCoord const & center, REAL radius, int surface, REAL open, REAL close, int owner );

    //! number of pits, closed ones included (what fell in is still falling)
    int PitCount() const { return static_cast< int >( pits_.size() ); }

    //! access a pit
    eTerrainPit const & Pit( int i ) const { return pits_[i]; }

    //! index of the pit that is open right now (SetTime) in the floor at height z at p, or -1
    int PitAt( eCoord const & p, REAL z ) const;

    //! parameters t in (0, 1] where the segment from p0 to p1 crosses the border of an open pit
    void PitCrossings( eCoord const & p0, eCoord const & p1, std::vector< REAL > & out ) const;

    //! index of the piece of track something at height z stands on at p, or -1
    int ZoneAt( eCoord const & p, REAL z ) const;

    //! the deck closest above height z at p (open traps don't count): its height, or a
    //! value of 1E+20 or more if there is none; index of the surface in index
    REAL CeilingAbove( eCoord const & p, REAL z, int & index ) const;

    //! the surface at p whose underside is at most tolerance away from height top
    //! (open traps don't count), the one closest to top; -1 if there is none
    int CeilingNear( eCoord const & p, REAL top, REAL tolerance ) const;

    //! slope of the given support (-1: ground) along dir
    REAL SupportSlope( int surface, eCoord const & dir ) const;

    //! smallest parameter t in (0, 1] where the segment p0 -> p1 crosses any surface boundary;
    //! returns 2 if there is no crossing
    REAL FirstCrossing( eCoord const & p0, eCoord const & p1 ) const;

    //! true if the vertical intervals [aLow, aHigh] and [bLow, bHigh] overlap.
    //! Touching intervals do not count as overlapping, so something exactly on
    //! top of a wall passes it.
    static bool VerticalOverlap( REAL aLow, REAL aHigh, REAL bLow, REAL bHigh );

    //! linear interpolation of a height between two wall coordinates
    static REAL Lerp( REAL pos0, REAL z0, REAL pos1, REAL z1, REAL pos );

    //! display color of a surface at the given height: blue low, amber middle, coral high;
    //! below the ground (valleys): teal shallow, violet middle, magenta deep
    static void HeightColor( REAL height, REAL & r, REAL & g, REAL & b );

    //! colors of the floors above the ground: never those of the teams
    enum Palette
    {
        Warm,       //!< amber and green, for blue against red
        Cool,       //!< blue and violet, for teams in orange, green or red
        Neutral     //!< violet and pink, for blue against orange or green
    };
    static void SetPalette( Palette palette );

private:
    std::vector< eTerrainSurface > surfaces_;
    std::vector< eTerrainZone > zones_;
    std::vector< eTerrainPit > pits_;
    bool verticalPlay_ = false;
    int  sunkenCount_ = 0;  //!< number of sunken surfaces
    int  revision_ = 0;     //!< counts changes of the surfaces
    int  trapCount_ = 0;    //!< number of trap surfaces
    mutable REAL time_ = 0; //!< game time traps are checked at

    //! height of the highest sunken surface containing p (tolerant), -1 if none; index in index
    REAL ValleyHeight( eCoord const & p, REAL zMax, int & index ) const;
};

//! vertical state of a moving object: either on a support, or flying on a parabola.
//! The height is a closed form function of time, so it is exact and deterministic
//! however the simulation time steps are chosen.
struct eVerticalState
{
    bool  airborne = false; //!< true while flying
    REAL  t0 = 0;           //!< time of take off
    REAL  z0 = 0;           //!< height at take off
    REAL  vz0 = 0;          //!< vertical speed at take off

    //! height while flying, at the given time
    REAL FlightZ( REAL time, REAL gravity ) const
    {
        REAL dt = time - t0;
        return z0 + vz0 * dt - REAL(.5) * gravity * dt * dt;
    }

    //! vertical speed while flying, at the given time
    REAL FlightVZ( REAL time, REAL gravity ) const
    {
        return vz0 - gravity * ( time - t0 );
    }
};

#endif
