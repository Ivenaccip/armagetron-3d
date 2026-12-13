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
#include <sstream>
#include <cmath>

// tolerance for "standing on" a surface
static const REAL se_terrainEpsilon = 1E-4f;

eTerrainSurface::eTerrainSurface( std::vector< eCoord > const & polygon, REAL a, REAL b, REAL c )
    : polygon_( polygon ), a_( a ), b_( b ), c_( c )
{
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
}

int eTerrain::AddSurface( eTerrainSurface const & surface )
{
    surfaces_.push_back( surface );
    return static_cast< int >( surfaces_.size() ) - 1;
}

REAL eTerrain::HeightAt( eCoord const & p ) const
{
    REAL best = 0;
    for ( auto const & surface: surfaces_ )
    {
        if ( surface.Contains( p ) )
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
    for ( size_t i = 0; i < surfaces_.size(); ++i )
    {
        eTerrainSurface const & surface = surfaces_[i];
        if ( surface.Contains( p ) )
        {
            REAL h = surface.PlaneHeight( p );
            if ( h > best && h <= z + se_terrainEpsilon )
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
        while ( corners >> corner )
        {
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
        AddSurface( surface );
        ++added;
    }
    return added;
}

// display color of a surface by its height, in three clearly different bands:
// blue up to 1.8, amber up to 3, coral above (no blends, they turn gray in between)
void eTerrain::HeightColor( REAL height, REAL & r, REAL & g, REAL & b )
{
    if ( height <= 1.8 )
    {
        r = .25; g = .55; b = 1;
    }
    else if ( height <= 3 )
    {
        r = 1; g = .72; b = .15;
    }
    else
    {
        r = 1; g = .38; b = .36;
    }
}
