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

#include "tMemManager.h"

#include "nConfig.h"

#include "gArena.h"

#include "eGrid.h"
#include "eSpawn.h"
#include "gWall.h"
#include "gParser.h"
#include "tRandom.h"
#include "eRectangle.h"
#include "gCycle.h"
#include "eTerrain.h"
#include "gArenaGen.h"
#include "gCity3D.h"
#include "gCityLook.h"
#include "gGame.h"
#include "tConsole.h"
#include "tConfiguration.h"
#include <sstream>
#include <string>

static float sizeMultiplier = .5f;
static nSettingItem<float> conf_mult ("REAL_ARENA_SIZE_FACTOR", sizeMultiplier);

// 3D fork: raised surfaces of the arena. Surfaces are separated by ';', each one is
// a list of corners "x,y,z" separated by spaces, in map coordinates (like the map file).
static tString sg_arenaSurfaces;
static nSettingItem<tString> sg_arenaSurfacesConf( "ARENA_SURFACES", sg_arenaSurfaces );

static void sg_BuildTerrain()
{
    eTerrain & terrain = eTerrain::Current();
    terrain.Clear();
    std::string errors;
    gCityGen::Zone const * city = gCity3D::Arena();
    terrain.AddSurfaces( city ? city->surfaces : std::string( sg_arenaSurfaces.c_str() ), sizeMultiplier, errors );
    if ( errors.size() > 0 )
    {
        con << "ARENA_SURFACES: " << errors.c_str() << "\n";
    }
    terrain.SetVerticalPlay( sg_CycleJumpEnabled() );
    if ( !terrain.IsFlat() )
    {
        con << "3D arena: " << terrain.SurfaceCount() << " raised surfaces, jumping " << ( sg_CycleJumpEnabled() ? "on" : "off" ) << ".\n";
    }
}

// 3D fork: arena presets for the "3D arena" menu entry. To add a map, add a line
// here (surfaces in ARENA_SURFACES format) and its two language strings.
struct gArena3DPreset
{
    char const * text;
    char const * help;
    char const * surfaces; // nullptr: leave ARENA_SURFACES and CYCLE_JUMP alone
    bool jump;
};

// marks the procedural preset: a new arena is generated for every match
static char const sg_procedural3D[] = "procedural";

static gArena3DPreset const sg_arena3DPresets[] =
{
    { "$game_menu_arena3d_config_text", "$game_menu_arena3d_config_help", nullptr, false },
    { "$game_menu_arena3d_flat_text", "$game_menu_arena3d_flat_help", "", false },
    { "$game_menu_arena3d_plateau_text", "$game_menu_arena3d_plateau_help",
      "200,200,4/300,200,4/300,300,4/200,300,4;"
      "200,140,0/300,140,0/300,200,4/200,200,4;"
      "140,200,0/200,200,4/200,300,4/140,300,0", true },
    // three terraces stacked in the middle, a straight staircase of ramps from the south
    { "$game_menu_arena3d_pyramid_text", "$game_menu_arena3d_pyramid_help",
      "150,150,1.2/350,150,1.2/350,350,1.2/150,350,1.2;"
      "190,190,2.4/310,190,2.4/310,310,2.4/190,310,2.4;"
      "225,225,3.6/275,225,3.6/275,275,3.6/225,275,3.6;"
      "225,100,0/275,100,0/275,150,1.2/225,150,1.2;"
      "225,150,1.2/275,150,1.2/275,190,2.4/225,190,2.4;"
      "225,190,2.4/275,190,2.4/275,225,3.6/225,225,3.6", true },
    // two east-west bridges made of ramps, each with a gap in the middle you have to jump
    { "$game_menu_arena3d_bridges_text", "$game_menu_arena3d_bridges_help",
      "60,130,0/240,130,3/240,170,3/60,170,0;"
      "260,130,3/440,130,0/440,170,0/260,170,3;"
      "80,330,0/235,330,4.5/235,370,4.5/80,370,0;"
      "265,330,4.5/420,330,0/420,370,0/265,370,4.5", true },
    // eight islands around the middle, each one a step higher than the last, and a ramp onto the first
    { "$game_menu_arena3d_islands_text", "$game_menu_arena3d_islands_help",
      "40,80,0/80,80,0.8/80,180,0.8/40,180,0;"
      "80,80,0.8/180,80,0.8/180,180,0.8/80,180,0.8;"
      "200,80,1.6/300,80,1.6/300,180,1.6/200,180,1.6;"
      "320,80,2.4/420,80,2.4/420,180,2.4/320,180,2.4;"
      "320,200,3.2/420,200,3.2/420,300,3.2/320,300,3.2;"
      "320,320,4/420,320,4/420,420,4/320,420,4;"
      "200,320,4.8/300,320,4.8/300,420,4.8/200,420,4.8;"
      "80,320,5.6/180,320,5.6/180,420,5.6/80,420,5.6;"
      "80,200,6.4/180,200,6.4/180,300,6.4/80,300,6.4", true },    // valleys: a deep bowl in the middle and four shallow dips in the corners,
    // each one a floor and four ramps sunk into the ground
    { "$game_menu_arena3d_valleys_text", "$game_menu_arena3d_valleys_help",
      "220,220,-6/280,220,-6/280,280,-6/220,280,-6;"
      "150,150,0/350,150,0/280,220,-6/220,220,-6;"
      "350,150,0/350,350,0/280,280,-6/280,220,-6;"
      "350,350,0/150,350,0/220,280,-6/280,280,-6;"
      "150,350,0/150,150,0/220,220,-6/220,280,-6;"
      "65,65,-3/95,65,-3/95,95,-3/65,95,-3;"
      "30,30,0/130,30,0/95,65,-3/65,65,-3;"
      "130,30,0/130,130,0/95,95,-3/95,65,-3;"
      "130,130,0/30,130,0/65,95,-3/95,95,-3;"
      "30,130,0/30,30,0/65,65,-3/65,95,-3;"
      "405,65,-3/435,65,-3/435,95,-3/405,95,-3;"
      "370,30,0/470,30,0/435,65,-3/405,65,-3;"
      "470,30,0/470,130,0/435,95,-3/435,65,-3;"
      "470,130,0/370,130,0/405,95,-3/435,95,-3;"
      "370,130,0/370,30,0/405,65,-3/405,95,-3;"
      "405,405,-3/435,405,-3/435,435,-3/405,435,-3;"
      "370,370,0/470,370,0/435,405,-3/405,405,-3;"
      "470,370,0/470,470,0/435,435,-3/435,405,-3;"
      "470,470,0/370,470,0/405,435,-3/435,435,-3;"
      "370,470,0/370,370,0/405,405,-3/405,435,-3;"
      "65,405,-3/95,405,-3/95,435,-3/65,435,-3;"
      "30,370,0/130,370,0/95,405,-3/65,405,-3;"
      "130,370,0/130,470,0/95,435,-3/95,405,-3;"
      "130,470,0/30,470,0/65,435,-3/95,435,-3;"
      "30,470,0/30,370,0/65,405,-3/65,435,-3", true },
    // procedural: hills and valleys made of ramps, a new arena for every match
    { "$game_menu_arena3d_procedural_text", "$game_menu_arena3d_procedural_help", sg_procedural3D, true },
};

// 3D fork: seed of procedural arenas. 0: a new random arena every match;
// any other number: always the arena of that seed
static int sg_arenaSeed = 0;
static tSettingItem<int> sg_arenaSeedConf( "ARENA_SEED", sg_arenaSeed );

// seed of the procedural arena in use (0: none)
static unsigned int sg_arenaSeedUsed = 0;

// the ARENA_SURFACES text of the procedural arena in use
static std::string sg_proceduralSurfaces;

// 3D fork: special pieces of track in procedural arenas (boosts, launch pads, gravity pads)
static bool sg_arenaPieces3D = true;
static tSettingItem<bool> sg_arenaPieces3DConf( "ARENA_PIECES_3D", sg_arenaPieces3D );

int gArena::Num3DPresets()
{
    return sizeof( sg_arena3DPresets ) / sizeof( sg_arena3DPresets[0] );
}

char const * gArena::Preset3DText( int preset )
{
    return sg_arena3DPresets[ preset ].text;
}

char const * gArena::Preset3DHelp( int preset )
{
    return sg_arena3DPresets[ preset ].help;
}

static void sg_LoadSettingLine( std::string const & line )
{
    std::istringstream s( line );
    tConfItemBase::LoadLine( s );
}

// generates a procedural arena and puts it into ARENA_SURFACES
static void sg_GenerateProcedural3D()
{
    unsigned int seed = sg_arenaSeed;
    if ( seed == 0 )
    {
        // recorded random numbers, so playing back a recording gives the same arena
        seed = 1 + static_cast< unsigned int >( tRandomizer::GetInstance().Get( 1000000000 ) );
    }
    sg_arenaSeedUsed = seed;
    std::string summary;
    sg_proceduralSurfaces = gArenaGen::Generate( seed, &summary, sg_arenaPieces3D );

    tCurrentAccessLevel level( tAccessLevel_Owner, true );
    sg_LoadSettingLine( std::string( "ARENA_SURFACES " ) + sg_proceduralSurfaces );
    con << "3D arena: procedural, seed " << static_cast< int >( seed ) << " (ARENA_SEED " << static_cast< int >( seed ) << " repeats it): " << summary.c_str() << ".\n";
}

static bool sg_IsProcedural3D( int preset )
{
    return preset > 0 && preset < gArena::Num3DPresets() && sg_arena3DPresets[ preset ].surfaces == sg_procedural3D;
}

// 3D fork: matches started on this machine, so the music knows when a new one begins
static unsigned int sg_matches3D = 0;

unsigned int gArena::Matches3D()
{
    return sg_matches3D;
}

void gArena::OnNewMatch3D()
{
    ++sg_matches3D;
    if ( sg_currentSettings && sg_IsProcedural3D( sg_currentSettings->arena3D ) )
    {
        sg_GenerateProcedural3D();
    }
}

unsigned int gArena::Seed3D()
{
    if ( sg_arenaSeedUsed && std::string( sg_arenaSurfaces.c_str() ) == sg_proceduralSurfaces )
    {
        return sg_arenaSeedUsed;
    }
    return 0;
}

void gArena::Apply3DPreset( int preset )
{
    if ( preset <= 0 || preset >= Num3DPresets() )
    {
        return;
    }
    gArena3DPreset const & p = sg_arena3DPresets[ preset ];
    if ( !p.surfaces )
    {
        return;
    }

    if ( p.surfaces == sg_procedural3D )
    {
        // keep the arena of the running match; make one if there is none yet
        // (new ones come with every new match, see OnNewMatch3D)
        if ( sg_proceduralSurfaces.empty() || std::string( sg_arenaSurfaces.c_str() ) != sg_proceduralSurfaces )
        {
            sg_GenerateProcedural3D();
        }
        if ( sg_CycleJumpEnabled() != p.jump )
        {
            tCurrentAccessLevel level( tAccessLevel_Owner, true );
            sg_LoadSettingLine( p.jump ? "CYCLE_JUMP 1" : "CYCLE_JUMP 0" );
        }
        return;
    }

    tCurrentAccessLevel level( tAccessLevel_Owner, true );
    if ( std::string( sg_arenaSurfaces.c_str() ) != p.surfaces )
    {
        sg_LoadSettingLine( std::string( "ARENA_SURFACES " ) + p.surfaces );
        if ( p.surfaces[0] == 0 )
        {
            sg_arenaSurfaces = "";
        }
    }
    if ( sg_CycleJumpEnabled() != p.jump )
    {
        sg_LoadSettingLine( p.jump ? "CYCLE_JUMP 1" : "CYCLE_JUMP 0" );
    }
}

static int axes = 4;
static nSettingItemWatched<int> conf_axes ("ARENA_AXES", axes,  nConfItemVersionWatcher::Group_Breaking, 6 );

// formation constants: how much wingmen are placed sideways and backwards
// relative to the leader
static REAL sg_spawnBack = 2.202896;
static REAL sg_spawnSide = 2.75362;
static tSettingItem< REAL > sg_spawnBackConf( "SPAWN_WINGMEN_BACK", sg_spawnBack );
static tSettingItem< REAL > sg_spawnSideConf( "SPAWN_WINGMEN_SIDE", sg_spawnSide );

gSpawnPoint::gSpawnPoint(const eCoord &loc,const eCoord &dir)
:eSpawnPoint(loc, dir)
{}

void gSpawnPoint::FindPos(eCoord &loc, eCoord &dir)
{
    int d,away;
    if (numberOfUses%2==1){
        d=1;
        away=(numberOfUses+1)/2;
    }
    else{
        d=-1;
        away=numberOfUses/2;
    }

    dir = direction;
    // 3D fork: in the city, the streets are narrow; whoever starts right next to the leader
    // cuts their way off with the first turn
    REAL const back = gCity3D::Arena() ? 10 : sg_spawnBack;
    loc = location * gArena::SizeMultiplier() - dir.Turn(back,-d*sg_spawnSide) * away * gCycle::SpeedMultiplier();
}

gArena::gArena():spawnPoints()
{
}

void gArena::NewSpawnPoint(const eCoord &loc,const eCoord &dir){
    gSpawnPoint *s=tNEW(gSpawnPoint) (loc,dir);
    spawnPoints.Add(s,s->id);
}


void gArena::RemoveAllSpawn() {
    while (spawnPoints.Len()){
        gSpawnPoint *s=spawnPoints(0);
        spawnPoints.Remove(s,s->id);
        delete s;
    }
}

gArena::~gArena()
{
    // usually, we would write this:
    // RemoveAllSpawn();

    // but because of a bug in GCC version 3.3.5 to 3.4.x (4.0 is unaffected),
    // we have to dublicate the code of the function.
    while (spawnPoints.Len())
    {
        gSpawnPoint *s=spawnPoints(0);
        spawnPoints.Remove(s,s->id);
        delete s;
    }
}

bool init_grid_in_process;

// from gGame.cpp
void exit_game_objects(eGrid *grid);

eCoord gArena::GetRandomPos(REAL factor) const
{
    tRandomizer & randomizer = tReproducibleRandomizer::GetInstance();
    REAL x = randomizer.Get();
    REAL y = randomizer.Get();
    //  REAL x = REAL(rand())/RAND_MAX;
    //  REAL y = REAL(rand())/RAND_MAX;

    //    return eCoord( sizeMultiplier * 500.0 * ( x * factor + .5f * ( 1 - factor ) ), sizeMultiplier * 500.0 * ( y * factor + .5f * ( 1 - factor ) ) );
    return eWallRim::GetBounds().GetPoint( eCoord( x * factor + .5f * ( 1 - factor ), y * factor + .5f * ( 1 - factor ) ) );
}

// 3D fork: the buildings of a zone of the city, and where the two rivals start
static void sg_BuildCity( eGrid * grid, gArena & arena, float sizeMultiplier )
{
    REAL color[3] = { 1, 1, 1 };
    gCityGen::Zone const * city = gCity3D::Arena();
    if ( city )
    {
        gCity3D::ArenaColor( color );
    }
    gWallRim::SetTint3D( color[0], color[1], color[2] );
    gCityLook::Build( city, sizeMultiplier, color );
    if ( !city )
    {
        return;
    }

    for ( gCityGen::Wall const & w: city->walls )
    {
        eCoord const start = eCoord( w.x0, w.y0 ) * sizeMultiplier, stop = eCoord( w.x1, w.y1 ) * sizeMultiplier;
        tJUST_CONTROLLED_PTR< gWallRim > wall = tNEW( gWallRim )( grid, 0, ( stop - start ).Norm(), w.height );
        wall->SetCityCell( w.inside );
        wall->SetPassHeight3D( w.over ? w.height : 0 );
        wall->SetLow3D( w.low );
        wall->SetEnds3D( w.top, w.foot );
        grid->DrawLine( grid->Insert( start ), stop, wall, 0 );
    }

    arena.RemoveAllSpawn();
    for ( gCityGen::Start const & start: city->starts )
    {
        arena.NewSpawnPoint( eCoord( start.x, start.y ), eCoord( start.dx, start.dy ) );
    }
}

void gArena::PrepareGrid(eGrid *grid, gParser *aParser)
{
    RemoveAllSpawn();

    init_grid_in_process=true;
    grid->Create();
    grid->SetWinding(axes);

    aParser->setSizeMultiplier(sizeMultiplier);
    aParser->Parse();
    sg_BuildCity( grid, *this, sizeMultiplier );

    // 3D fork: the map may have changed the surface settings
    sg_BuildTerrain();

    init_grid_in_process=false;

    int i;
    for(i=0;i<spawnPoints.Len();i++)
        spawnPoints(i)->Clear();

    // update arena bounds
    eWallRim::UpdateBounds();
}

// find the closest gSpawnPoint to a location 
gSpawnPoint * gArena::ClosestSpawnPoint(eCoord pos)
{
    gSpawnPoint *ret=NULL;
    REAL distance = -1;

    for(int i=0;i<spawnPoints.Len();i++)
    {
        // get the distance
        REAL tempDistance = (pos - (spawnPoints(i)->location * SizeMultiplier())).Norm();

        if ((tempDistance < distance) || (distance < 0))
        {
            ret = spawnPoints(i);
            distance = tempDistance;

            //con << "Spawn point chosen: " << spawnPoints(i)->location << " " << pos << '\n';
        }
//        else
            //con << "Spawn point not chosen: " << spawnPoints(i)->location << " " << pos << '\n';
    }

    if (!ret)
        tERR_ERROR("No spawnpoint available!");

    return ret;
} 

// find the best gSpawnPoint
gSpawnPoint * gArena::LeastDangerousSpawnPoint()
{
    REAL mindanger=1E+30;
    gSpawnPoint *ret=NULL;

    for(int i=0;i<spawnPoints.Len();i++)
    {
        REAL newDanger = spawnPoints(i)->Danger();
        if (newDanger < mindanger - EPS )
        {
            ret = spawnPoints(i);
            mindanger = newDanger;
        }
    }

    if (!ret)
    {
        throw tGenericException( "No spawnpoint available." );
    }

#ifdef DEBUG
    //	std::cout << "Spawn at " << ret->location << "\n";
#endif

    return ret;
}

float gArena::SizeMultiplier()
{
    return sizeMultiplier;
}

void gArena::SetSizeMultiplier(float mult)
{
    conf_mult.Set( mult );
}

float gArena::GetSizeMultiplier()
{
    return sizeMultiplier;
}
