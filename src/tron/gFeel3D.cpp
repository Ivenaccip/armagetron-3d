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

#include "gFeel3D.h"

#include "tConfiguration.h"
#include "tLocale.h"
#include "tSysTime.h"

#ifndef DEDICATED
#include "cockpit/cCockpit.h"
#include "rConsole.h"
#include "rSDL.h"
#endif

#include <algorithm>

static int sg_haptics3D = 2;
static tConfItem< int > sg_haptics3DConf( "HAPTICS_3D", sg_haptics3D );

int & gFeel3D::Strength()
{
    return sg_haptics3D;
}

void gFeel3D::Color( Kind kind, REAL rgb[3] )
{
    static REAL const colors[ KindCount ][3] = { { .4, 1, .5 }, { .35, .85, 1 }, { 1, .6, .15 }, { 1, .25, .25 } };
    std::copy( colors[ kind ], colors[ kind ] + 3, rgb );
}

#ifdef DEDICATED

void gFeel3D::Notice( tOutput const &, Kind, int, REAL ) {}
std::vector< gFeel3D::Shown > gFeel3D::Notices() { return {}; }
void gFeel3D::Vibrate( Buzz ) {}

#else

namespace
{
struct Entry
{
    tString text;
    gFeel3D::Kind kind;
    int side;
    double until;
};
std::vector< Entry > sg_notices; // the newest first
}

void gFeel3D::Notice( tOutput const & text, Kind kind, int side, REAL seconds )
{
    if ( !sg_hud3D )
    {
        REAL rgb[3];
        Color( kind, rgb );
        con.CenterDisplay( tString( text ), seconds, rgb[0], rgb[1], rgb[2] );
        return;
    }
    sg_notices.insert( sg_notices.begin(), Entry{ tString( text ), kind, side, tSysTimeFloat() + seconds } );
    if ( sg_notices.size() > 2 )
    {
        sg_notices.resize( 2 );
    }
}

std::vector< gFeel3D::Shown > gFeel3D::Notices()
{
    double const fade = .25, now = tSysTimeFloat();
    std::vector< Shown > shown;
    for ( Entry const & entry: sg_notices )
    {
        REAL const alpha = std::min( 1., ( entry.until + fade - now ) / fade );
        if ( alpha > 0 )
        {
            shown.push_back( Shown{ entry.text, entry.kind, entry.side, alpha } );
        }
    }
    return shown;
}

void gFeel3D::Vibrate( Buzz buzz )
{
    if ( sg_haptics3D <= 0 )
    {
        return;
    }
    // how long (ms), how strong (1..255), and how long until something as weak may follow (s)
    static struct { int time, power; double pause; } const kinds[] = { { 14, 45, .13 }, { 20, 120, .05 }, { 38, 190, .1 }, { 170, 255, .5 } };
    static double busy = 0;
    static int last = 0;
    double const now = tSysTimeFloat();
    if ( now < busy && buzz <= last )
    {
        return;
    }
    busy = now + kinds[ buzz ].pause;
    last = buzz;
#ifdef __ANDROID__
    int const power = sg_haptics3D == 1 ? kinds[ buzz ].power * 11 / 20 : kinds[ buzz ].power;
    SDL_AndroidSendMessage( 0x8001, power << 16 | kinds[ buzz ].time ); // GameActivity.onUnhandledMessage
#endif
}

#endif
