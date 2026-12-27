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

#include "eTerrain.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <cmath>

// tolerance for "standing on" a surface
static const REAL se_terrainEpsilon = 1E-4f;

// tolerance for the borders of valley surfaces: cycles get moved exactly onto
// surface borders, and a point on a shared border must still belong to a surface
static const REAL se_valleyBorderEpsilon = 1E-3f;

// a value below every real height
static const REAL se_noHeight = -1E+20f;

// what is below an open hole: nothing to stand on
static const REAL se_voidHeight = -1E+6f;

eTerrainSurface::eTerrainSurface( std::vector< eCoord > const & polygon, REAL a, REAL b, REAL c )
    : polygon_( polygon ), a_( a ), b_( b ), c_( c ), sunken_( false )
{
    // sunken: no corner above the ground, at least one clearly below it
    if ( polygon_.size() >= 3 )
    {
        REAL highest = se_noHeight, lowest = -se_noHeight;
        for ( auto const & p: polygon_ )
        {
            REAL h = PlaneHeight( p );
            highest = std::max( highest, h );
            lowest  = std::min( lowest, h );
        }
        sunken_ = highest <= se_terrainEpsilon && lowest < -se_terrainEpsilon;
        flat0_  = highest <= se_terrainEpsilon && lowest >= -se_terrainEpsilon;
    }
}

bool eTerrainSurface::OpenAt( REAL time ) const
{
    if ( !IsTrap() )
    {
        return false;
    }
    REAL u = std::fmod( time - phase_, period_ );
    if ( u < 0 )
    {
        u += period_;
    }
    return u >= period_ - open_;
}

REAL eTerrainSurface::TimeToOpen( REAL time ) const
{
    if ( !IsTrap() )
    {
        return 1E+20;
    }
    REAL u = std::fmod( time - phase_, period_ );
    if ( u < 0 )
    {
        u += period_;
    }
    return u >= period_ - open_ ? 0 : period_ - open_ - u;
}

bool eTerrainSurface::ContainsTolerant( eCoord const & p, REAL eps ) const
{
    if ( Contains( p ) )
    {
        return true;
    }

    // close to the border?
    size_t n = polygon_.size();
    if ( n < 3 )
    {
        return false;
    }
    REAL eps2 = eps * eps;
    for ( size_t i = 0, j = n - 1; i < n; j = i++ )
    {
        eCoord const & a = polygon_[j];
        eCoord e = polygon_[i] - a;
        REAL len2 = e.NormSquared();
        REAL t = len2 > 0 ? eCoord::F( e, p - a ) / len2 : 0;
        t = std::max( REAL(0), std::min( REAL(1), t ) );
        eCoord closest = a + e * t;
        if ( ( p - closest ).NormSquared() <= eps2 )
        {
            return true;
        }
    }
    return false;
}

bool eTerrainSurface::Contains( eCoord const & p ) const
{
    bool inside = false;
    size_t n = polygon_.size();
    if ( n < 3 )
    {
        return false;
    }

    for ( size_t i = 0, j = n - 1; i < n; j = i++ )
    {
        eCoord const & pi = polygon_[i];
        eCoord const & pj = polygon_[j];
        if ( ( pi.y > p.y ) != ( pj.y > p.y ) )
        {
            REAL xCross = pj.x + ( p.y - pj.y ) * ( pi.x - pj.x ) / ( pi.y - pj.y );
            if ( p.x < xCross )
            {
                inside = !inside;
            }
        }
    }

    return inside;
}

void eTerrainSurface::Crossings( eCoord const & p0, eCoord const & p1, std::vector< REAL > & out ) const
{
    size_t n = polygon_.size();
    if ( n < 3 )
    {
        return;
    }

    eCoord d = p1 - p0;
    for ( size_t i = 0, j = n - 1; i < n; j = i++ )
    {
        eCoord const & a = polygon_[j];
        eCoord e = polygon_[i] - a;

        // solve p0 + t d = a + s e
        REAL denom = d.x * e.y - d.y * e.x;
        if ( denom == 0 )
        {
            continue; // parallel
        }
        eCoord w = a - p0;
        REAL t = ( w.x * e.y - w.y * e.x ) / denom;
        REAL s = ( w.x * d.y - w.y * d.x ) / denom;
        if ( t > 0 && t <= 1 && s >= 0 && s <= 1 )
        {
            out.push_back( t );
        }
    }
}

eTerrain & eTerrain::Current()
{
    static eTerrain terrain;
    return terrain;
}

void eTerrain::Clear()
{
    surfaces_.clear();
    zones_.clear();
    pits_.clear();
    sunkenCount_ = 0;
    trapCount_ = 0;
    ++revision_;
}

int eTerrain::AddSurface( eTerrainSurface const & surface )
{
    surfaces_.push_back( surface );
    ++revision_;
    if ( surface.IsTrap() )
    {
        ++trapCount_;
    }
    if ( surface.Sunken() )
    {
        ++sunkenCount_;
    }
    return static_cast< int >( surfaces_.size() ) - 1;
}

void eTerrain::AddPit( eCoord const & center, REAL radius, int surface, REAL open, REAL close, int owner )
{
    eTerrainPit pit;
    pit.center = center;
    pit.radius = radius;
    pit.open = open;
    pit.close = close;
    pit.owner = owner;
    if ( surface >= 0 && surface < SurfaceCount() )
    {
        pit.a = surfaces_[surface].A();
        pit.b = surfaces_[surface].B();
        pit.c = surfaces_[surface].C();
    }
    pits_.push_back( pit );
}

// how far a floor may be from the plane of a pit to be the one with the pit
static const REAL se_pitTolerance = .5;

int eTerrain::PitAt( eCoord const & p, REAL z ) const
{
    for ( size_t i = 0; i < pits_.size(); ++i )
    {
        eTerrainPit const & pit = pits_[i];
        if ( time_ >= pit.open && time_ < pit.close && ( p - pit.center ).NormSquared() < pit.radius * pit.radius &&
             std::fabs( pit.PlaneHeight( p ) - z ) < se_pitTolerance )
        {
            return static_cast< int >( i );
        }
    }
    return -1;
}

void eTerrain::PitCrossings( eCoord const & p0, eCoord const & p1, std::vector< REAL > & out ) const
{
    eCoord d = p1 - p0;
    REAL dd = d.NormSquared();
    for ( auto const & pit: pits_ )
    {
        if ( time_ < pit.open || time_ >= pit.close || dd <= 0 )
        {
            continue;
        }
        // solve |p0 + t d - center| = radius
        eCoord w = p0 - pit.center;
        REAL half = eCoord::F( w, d ) / dd;
        REAL disc = half * half - ( w.NormSquared() - pit.radius * pit.radius ) / dd;
        if ( disc <= 0 )
        {
            continue;
        }
        REAL root = std::sqrt( disc );
        for ( REAL t: { -half - root, -half + root } )
        {
            if ( t > 0 && t <= 1 )
            {
                out.push_back( t );
            }
        }
    }
}

REAL eTerrain::ValleyHeight( eCoord const & p, REAL zMax, int & index ) const
{
    REAL best = se_noHeight;
    index = -1;
    for ( size_t i = 0; i < surfaces_.size(); ++i )
    {
        eTerrainSurface const & surface = surfaces_[i];
        if ( surface.Sunken() && surface.ContainsTolerant( p, se_valleyBorderEpsilon ) )
        {
            REAL h = surface.PlaneHeight( p );
            if ( h > best && h <= zMax )
            {
                best = h;
                index = static_cast< int >( i );
            }
        }
    }
    return best;
}

bool eTerrain::InValley( eCoord const & p ) const
{
    if ( sunkenCount_ == 0 )
    {
        return false;
    }
    for ( auto const & surface: surfaces_ )
    {
        // tolerant test: points exactly on the border between two valley surfaces
        // must not fall back to the ground; on the rim both heights are 0 anyway
        if ( surface.Sunken() && surface.ContainsTolerant( p, se_valleyBorderEpsilon ) )
        {
            return true;
        }
    }
    return false;
}

bool eTerrain::InOpenHole( eCoord const & p ) const
{
    if ( trapCount_ == 0 )
    {
        return false;
    }
    for ( auto const & surface: surfaces_ )
    {
        if ( surface.IsHole() && surface.OpenAt( time_ ) && surface.Contains( p ) )
        {
            return true;
        }
    }
    return false;
}

REAL eTerrain::FloorHeight( eCoord const & p ) const
{
    if ( !InValley( p ) )
    {
        return 0;
    }
    int index;
    REAL h = ValleyHeight( p, -se_noHeight, index );
    return index >= 0 ? h : 0;
}

REAL eTerrain::HeightAt( eCoord const & p ) const
{
    // in a valley, the ground is replaced by the valley surfaces
    REAL best = 0;
    if ( sunkenCount_ > 0 && InValley( p ) )
    {
        int index;
        best = ValleyHeight( p, -se_noHeight, index );
        if ( index < 0 )
        {
            best = 0;
        }
    }
    for ( auto const & surface: surfaces_ )
    {
        if ( !surface.Sunken() && surface.Contains( p ) && !surface.OpenAt( time_ ) )
        {
            REAL h = surface.PlaneHeight( p );
            if ( h > best )
            {
                best = h;
            }
        }
    }
    return best;
}

REAL eTerrain::Support( eCoord const & p, REAL z, int & index ) const
{
    REAL best = 0;
    index = -1;

    // traps: over an open hole there is no ground; and something that fell below
    // the ground level can't land on it any more
    if ( ( trapCount_ > 0 || !pits_.empty() ) && ( z < -se_terrainEpsilon || InOpenHole( p ) || PitAt( p, 0 ) >= 0 ) && !( sunkenCount_ > 0 && InValley( p ) ) )
    {
        best = se_voidHeight;
    }

    // in a valley, the valley surfaces replace the ground
    if ( sunkenCount_ > 0 && InValley( p ) )
    {
        best = ValleyHeight( p, z + se_terrainEpsilon, index );
        if ( index < 0 )
        {
            // below all valley surfaces (should not happen): stand on the lowest one
            REAL lowest = -se_noHeight;
            for ( size_t i = 0; i < surfaces_.size(); ++i )
            {
                eTerrainSurface const & surface = surfaces_[i];
                if ( surface.Sunken() && surface.ContainsTolerant( p, se_valleyBorderEpsilon ) && surface.PlaneHeight( p ) < lowest )
                {
                    lowest = surface.PlaneHeight( p );
                    index = static_cast< int >( i );
                }
            }
            best = index >= 0 ? lowest : 0;
        }
        // pits: nothing there while they are open, and no way back up for what fell in
        if ( !pits_.empty() && ( PitAt( p, best ) >= 0 || z < best - se_pitTolerance ) )
        {
            best = se_voidHeight;
            index = -1;
        }
    }

    for ( size_t i = 0; i < surfaces_.size(); ++i )
    {
        eTerrainSurface const & surface = surfaces_[i];
        if ( !surface.Sunken() && surface.Contains( p ) && !surface.OpenAt( time_ ) )
        {
            REAL h = surface.PlaneHeight( p );
            if ( h > best && h <= z + se_terrainEpsilon && PitAt( p, h ) < 0 )
            {
                best = h;
                index = static_cast< int >( i );
            }
        }
    }
    return best;
}

REAL eTerrain::HeightBelow( eCoord const & p, REAL z ) const
{
    int index;
    return Support( p, z, index );
}

REAL eTerrain::LowestBetween( eCoord const & p, REAL zLow, REAL zHigh ) const
{
    REAL best = zHigh;
    for ( auto const & surface: surfaces_ )
    {
        if ( surface.Contains( p ) )
        {
            REAL h = surface.PlaneHeight( p );
            if ( h > zLow && h < best )
            {
                best = h;
            }
        }
    }
    return best;
}

bool eTerrainZone::OnAt( REAL time ) const
{
    if ( kind != Boost || period <= 0 || on >= period )
    {
        return true;
    }
    REAL u = std::fmod( time - phase, period );
    if ( u < 0 )
    {
        u += period;
    }
    return u < on;
}

REAL eTerrainZone::TimeToSwitch( REAL time ) const
{
    if ( kind != Boost || period <= 0 || on >= period )
    {
        return 1E+20;
    }
    REAL u = std::fmod( time - phase, period );
    if ( u < 0 )
    {
        u += period;
    }
    return u < on ? on - u : period - u;
}

eCoord eTerrainZone::Middle() const
{
    eCoord sum( 0, 0 );
    auto const & polygon = area.Polygon();
    for ( auto const & c: polygon )
    {
        sum = sum + c;
    }
    return polygon.empty() ? sum : sum * ( REAL(1) / polygon.size() );
}

int eTerrain::ZoneAt( eCoord const & p, REAL z ) const
{
    for ( size_t i = 0; i < zones_.size(); ++i )
    {
        eTerrainZone const & zone = zones_[i];
        if ( zone.area.Contains( p ) && std::fabs( zone.area.PlaneHeight( p ) - z ) < .15 )
        {
            return static_cast< int >( i );
        }
    }
    return -1;
}

REAL eTerrain::CeilingAbove( eCoord const & p, REAL z, int & index ) const
{
    REAL best = 1E+20;
    index = -1;
    for ( size_t i = 0; i < surfaces_.size(); ++i )
    {
        eTerrainSurface const & surface = surfaces_[i];
        if ( !surface.Sunken() && surface.Contains( p ) && !surface.OpenAt( time_ ) )
        {
            REAL h = surface.PlaneHeight( p );
            if ( h > z + se_terrainEpsilon && h < best )
            {
                best = h;
                index = static_cast< int >( i );
            }
        }
    }
    return best;
}

int eTerrain::CeilingNear( eCoord const & p, REAL top, REAL tolerance ) const
{
    int index = -1;
    REAL best = tolerance;
    for ( size_t i = 0; i < surfaces_.size(); ++i )
    {
        eTerrainSurface const & surface = surfaces_[i];
        if ( !surface.Sunken() && surface.Contains( p ) && !surface.OpenAt( time_ ) )
        {
            REAL d = std::fabs( surface.PlaneHeight( p ) - top );
            if ( d <= best && PitAt( p, surface.PlaneHeight( p ) ) < 0 )
            {
                best = d;
                index = static_cast< int >( i );
            }
        }
    }
    return index;
}

REAL eTerrain::SupportSlope( int surface, eCoord const & dir ) const
{
    if ( surface < 0 || surface >= SurfaceCount() )
    {
        return 0;
    }
    return surfaces_[surface].Slope( dir );
}

REAL eTerrain::FirstCrossing( eCoord const & p0, eCoord const & p1 ) const
{
    static std::vector< REAL > crossings;
    crossings.clear();
    for ( auto const & surface: surfaces_ )
    {
        surface.Crossings( p0, p1, crossings );
    }
    REAL best = 2;
    for ( REAL t: crossings )
    {
        best = std::min( best, t );
    }
    return best;
}

bool eTerrain::VerticalOverlap( REAL aLow, REAL aHigh, REAL bLow, REAL bHigh )
{
    return aLow < bHigh && bLow < aHigh;
}

REAL eTerrain::Lerp( REAL pos0, REAL z0, REAL pos1, REAL z1, REAL pos )
{
    REAL div = pos1 - pos0;
    if ( div <= 0 )
    {
        return z0;
    }
    REAL alpha = ( pos - pos0 ) / div;
    return z0 + alpha * ( z1 - z0 );
}

bool eTerrain::MakeSurface( std::vector< eCoord > const & polygon, std::vector< REAL > const & heights, eTerrainSurface & out )
{
    size_t n = std::min( polygon.size(), heights.size() );
    if ( n < 3 )
    {
        return false;
    }

    // find three corners that span a plane: the first, the one farthest from it,
    // and the one farthest from the line between those two
    size_t i1 = 0;
    REAL best = 0;
    for ( size_t i = 1; i < n; ++i )
    {
        REAL d = ( polygon[i] - polygon[0] ).NormSquared();
        if ( d > best )
        {
            best = d;
            i1 = i;
        }
    }
    if ( i1 == 0 )
    {
        return false;
    }
    eCoord line = polygon[i1] - polygon[0];
    size_t i2 = 0;
    best = 0;
    for ( size_t i = 1; i < n; ++i )
    {
        REAL d = std::fabs( line * ( polygon[i] - polygon[0] ) );
        if ( d > best )
        {
            best = d;
            i2 = i;
        }
    }
    if ( i2 == 0 || best < 1E-6 * line.NormSquared() )
    {
        return false;
    }

    // solve z = a x + b y + c through the three corners
    eCoord p0 = polygon[0], p1 = polygon[i1], p2 = polygon[i2];
    REAL z0 = heights[0], z1 = heights[i1], z2 = heights[i2];
    eCoord d1 = p1 - p0, d2 = p2 - p0;
    REAL det = d1.x * d2.y - d1.y * d2.x;
    REAL a = ( ( z1 - z0 ) * d2.y - ( z2 - z0 ) * d1.y ) / det;
    REAL b = ( d1.x * ( z2 - z0 ) - d2.x * ( z1 - z0 ) ) / det;
    REAL c = z0 - a * p0.x - b * p0.y;

    out = eTerrainSurface( std::vector< eCoord >( polygon.begin(), polygon.begin() + n ), a, b, c );
    return true;
}

int eTerrain::AddSurfaces( std::string const & description, REAL scale, std::string & errors )
{
    int added = 0;
    std::stringstream all( description );
    std::string one;
    while ( std::getline( all, one, ';' ) )
    {
        std::vector< eCoord > polygon;
        std::vector< REAL > heights;
        // corners may be separated by spaces or by '/' (config files cut values at spaces)
        std::replace( one.begin(), one.end(), '/', ' ' );
        std::stringstream corners( one );
        std::string corner;
        bool bad = false;
        double period = 0, open = 0, phase = 0;
        bool isZone = false;
        eTerrainZone zone;
        while ( corners >> corner )
        {
            // special piece of track: "@kind,values"
            if ( corner[0] == '@' && corner.size() > 1 )
            {
                std::vector< double > v;
                std::stringstream parse( corner.substr( 2 ) );
                std::string number;
                while ( std::getline( parse, number, ',' ) )
                {
                    if ( !number.empty() )
                    {
                        v.push_back( std::atof( number.c_str() ) );
                    }
                }
                isZone = true;
                switch ( corner[1] )
                {
                case 'b':
                    zone.kind = eTerrainZone::Boost;
                    bad = v.size() < 5;
                    if ( !bad )
                    {
                        zone.period = v[0]; zone.on = v[1]; zone.phase = v[2];
                        zone.dir = eCoord( v[3], v[4] );
                    }
                    break;
                case 'l':
                    zone.kind = eTerrainZone::Launch;
                    bad = v.size() < 4;
                    if ( !bad )
                    {
                        zone.dir = eCoord( v[0], v[1] );
                        zone.distance = v[2] * scale;
                        zone.targetZ = v[3];
                    }
                    break;
                case 'i':
                    zone.kind = eTerrainZone::Invert;
                    bad = v.size() < 1;
                    if ( !bad )
                    {
                        zone.seconds = v[0];
                    }
                    if ( v.size() >= 3 )
                    {
                        zone.dir = eCoord( v[1], v[2] );
                    }
                    break;
                case 'n':
                    zone.kind = eTerrainZone::Nitro;
                    break;
                case 's':
                    zone.kind = eTerrainZone::Shield;
                    break;
                default:
                    bad = true;
                }
                REAL norm = zone.dir.Norm();
                if ( norm > 0 )
                {
                    zone.dir = zone.dir * ( 1 / norm );
                }
                if ( bad )
                {
                    break;
                }
                continue;
            }
            // trap timing: "!period,open,phase"
            if ( corner[0] == '!' )
            {
                char c1, c2;
                std::stringstream parse( corner.substr( 1 ) );
                if ( !( parse >> period >> c1 >> open >> c2 >> phase ) || c1 != ',' || c2 != ',' )
                {
                    bad = true;
                    break;
                }
                continue;
            }
            double x, y, z;
            char c1, c2;
            std::stringstream parse( corner );
            if ( !( parse >> x >> c1 >> y >> c2 >> z ) || c1 != ',' || c2 != ',' )
            {
                bad = true;
                break;
            }
            polygon.push_back( eCoord( x * scale, y * scale ) );
            heights.push_back( z );
        }
        if ( polygon.empty() && !bad )
        {
            continue;
        }
        eTerrainSurface surface;
        if ( bad || !MakeSurface( polygon, heights, surface ) )
        {
            errors += "bad surface \"" + one + "\"; ";
            continue;
        }
        if ( isZone )
        {
            zone.area = surface;
            AddZone( zone );
            continue;
        }
        if ( period > 0 && open > 0 && open < period )
        {
            surface.SetTrap( period, open, phase );
        }
        AddSurface( surface );
        ++added;
    }
    return added;
}

// display color of a surface by its height, in three clearly different bands:
// blue up to 1.8, amber up to 3, coral above (no blends, they turn gray in between).
// Valleys get their own three bands by depth: teal, violet, magenta.
static eTerrain::Palette se_palette = eTerrain::Warm;

void eTerrain::SetPalette( Palette palette )
{
    se_palette = palette;
}

void eTerrain::HeightColor( REAL height, REAL & r, REAL & g, REAL & b )
{
    if ( height < -se_terrainEpsilon )
    {
        if ( height >= -1.8 )
        {
            r = .15; g = .85; b = .75;
        }
        else if ( height >= -3 )
        {
            r = .62; g = .45; b = 1;
        }
        else
        {
            r = .95; g = .3; b = .78;
        }
    }
    // 3D fork: no blue or red above the ground, those are the team colors: ramps
    // white, first floor amber, second floor green
    else if ( height <= 1.8 )
    {
        r = .82; g = .86; b = .92;
    }
    else if ( se_palette == Neutral )
    {
        r = height <= 3 ? .72 : 1; g = height <= 3 ? .5 : .55; b = height <= 3 ? 1 : .85;
    }
    else if ( se_palette == Cool )
    {
        r = height <= 3 ? .35 : .8; g = height <= 3 ? .62 : .45; b = 1;
    }
    else if ( height <= 3 )
    {
        r = 1; g = .72; b = .15;
    }
    else
    {
        r = .35; g = 1; b = .55;
    }
}
