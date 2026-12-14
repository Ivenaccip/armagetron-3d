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

#ifndef ArmageTron_ARENA_H
#define ArmageTron_ARENA_H

#include "tList.h"
#include "eCoord.h"
#include "eSpawn.h"

class eGrid;
class gParser;
class gArena;

class gSpawnPoint: public eSpawnPoint
{
    friend class gArena;

protected:
    void FindPos(eCoord &loc,eCoord &dir);

public:
    gSpawnPoint(const eCoord &loc,const eCoord &dir);
};

// the fighting arena
class gArena{
    friend class gSpawnPoint;
    friend class gParser;

public:
    void NewSpawnPoint(const eCoord &loc,const eCoord &dir);

    gArena();
    virtual ~gArena();

    // draw the gArena
    virtual void PrepareGrid(eGrid *grid, gParser *aParser);

    // get a random position
    virtual eCoord		GetRandomPos( REAL factor ) const;

    // find the closes gSpawnPoint 
    gSpawnPoint * ClosestSpawnPoint(eCoord loc);

    // find the best gSpawnPoint
    gSpawnPoint * LeastDangerousSpawnPoint();

    // access the size multiplier
    static float	SizeMultiplier();
    static void     SetSizeMultiplier(float mult);

    // 3D fork: arena presets selectable from the game settings menu.
    // Preset 0 keeps ARENA_SURFACES and CYCLE_JUMP as configured.
    static int          Num3DPresets();
    static char const * Preset3DText( int preset );
    static char const * Preset3DHelp( int preset );
    static void         Apply3DPreset( int preset );
    static void         OnNewMatch3D();        //!< a new match starts: new procedural arena if that preset is chosen
    static unsigned int Seed3D();              //!< seed of the procedural arena in use (0: none)
    static unsigned int Matches3D();           //!< how many matches have started here (each one gets new music)
    static float    GetSizeMultiplier();

    void RemoveAllSpawn();

private:
    tList<gSpawnPoint> spawnPoints; //!< the list of active spawn points
};

#endif
