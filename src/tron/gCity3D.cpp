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

#include "gCity3D.h"

#include "eTeam.h"
#include "gArena.h"
#include "gSide3D.h"
#include "tConfiguration.h"
#include "tLocale.h"
#include "tRandom.h"
#include "nNetwork.h"

#ifndef DEDICATED
#include "gCycle.h"
#include "gGame.h"
#include "gScreen3D.h"
#include "rRender.h"
#include "rScreen.h"
#include "tDirectories.h"
#include "tSysTime.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    int const s_zones = 9;
    int const s_wins = 2;       // rounds to win a duel
    int const s_hired = 3;      // most riders the player can have in a zone
    int const s_rivals = 4;     // and most the others can have
    REAL const s_sizeFactor = -3.25;

    // zone 0 is in the south west, zone 2 in the south east
    gCityGen::Terrain const s_terrains[ s_zones ] =
    {
        gCityGen::Levels,   gCityGen::Alleys, gCityGen::Bridges,
        gCityGen::Bridges,  gCityGen::Plaza,  gCityGen::Avenues,
        gCityGen::Avenues,  gCityGen::Levels, gCityGen::Alleys,
    };

    // who holds what when a war begins: everybody one zone that suits them and one that does not
    int const s_owners[ s_zones ] =
    {
        gSide3D::Blue,  gSide3D::Blue, gSide3D::Orange,
        gSide3D::Green, gSide3D::None, gSide3D::Orange,
        gSide3D::Green, gSide3D::Red,  gSide3D::Red,
    };

    // one zone for tests and for servers: 0 to 4, the terrain (gCityGen::Terrain); -1: off
    int sg_terrain = -1;
    tSettingItem< int > sg_terrainConf( "CITY_TERRAIN_3D", sg_terrain );
    int sg_terrainSeed = 1;
    tSettingItem< int > sg_terrainSeedConf( "CITY_TERRAIN_SEED_3D", sg_terrainSeed );

    // the duel that is played
    struct Duel
    {
        bool on = false;
        gCityGen::Zone zone;
        int where = 0;              // which zone
        int owner = gSide3D::None;  // of the zone
        int wins[2] = { 0, 0 };     // of the player and the rival
        int riders[2] = { 1, 1 };
        bool Over() const { return wins[0] >= s_wins || wins[1] >= s_wins; }
    } sg_duel;

    // what is left of crashes in this war, the oldest first: "zone,x,y,z,color/...", x and y in
    // the coordinates of the zone, the color three hexadecimal digits
    tString sg_marks;
    tConfItem< tString > sg_marksConf( "CITY_MARKS_3D", sg_marks );
    size_t const s_marks = 16;  // most of them in one zone

    // the latest news of the war, for the screens: "kind,side,zone/..."; kinds are 1: took it,
    // 2: defended it, 3: stays free
    tString sg_news;
    tConfItem< tString > sg_newsConf( "CITY_NEWS_3D", sg_news );
    size_t const s_news = 4;

    std::vector< std::string > Parts( tString const & text )
    {
        std::vector< std::string > parts( 1 );
        for ( char const * c = text.c_str(); *c; ++c )
        {
            if ( *c == '/' )
            {
                parts.push_back( "" );
            }
            else
            {
                parts.back() += *c;
            }
        }
        if ( parts.back().empty() )
        {
            parts.pop_back();
        }
        return parts;
    }

    tString Join( std::vector< std::string > const & parts )
    {
        std::string text;
        for ( std::string const & part: parts )
        {
            text += ( text.empty() ? "" : "/" ) + part;
        }
        return tString( text.c_str() );
    }

    // the zone of a mark; -1: it makes no sense
    int ReadMark( std::string const & text, gCity3D::Mark & mark )
    {
        int zone = -1, x = 0, y = 0, z = 0;
        unsigned int color = 0;
        if ( std::sscanf( text.c_str(), "%d,%d,%d,%d,%3x", &zone, &x, &y, &z, &color ) != 5 )
        {
            return -1;
        }
        mark.x = x;
        mark.y = y;
        mark.z = z;
        for ( int i = 0; i < 3; ++i )
        {
            mark.rgb[i] = ( color >> ( 8 - 4 * i ) & 15 ) / REAL( 15 );
        }
        return zone;
    }

    int sg_units = 20;
    tConfItem< int > sg_unitsConf( "UNITS_3D", sg_units );

    // a unit for every point; nobody has to pay for losing some
    void Earn( eTeam const & team, int points )
    {
        if ( points > 0 && team.NumHumanPlayers() > 0 && gCity3D::Units() >= 0 )
        {
            sg_units += points;
        }
    }

    struct EarnHook
    {
        EarnHook() { eTeam::scoreHook3D = &Earn; }
    } sg_earnHook;
}

int gCity3D::Units()
{
    return gSide3D::Enabled() && gSide3D::InPlay() ? sg_units : -1;
}

int gCity3D::Riders( int team )
{
    return sg_duel.riders[ team ];
}

bool gCity3D::InDuel()
{
    return sg_duel.on;
}

gCityGen::Zone const * gCity3D::Arena()
{
    if ( sg_duel.on )
    {
        return &sg_duel.zone;
    }
    if ( sg_terrain < 0 || sg_terrain >= gCityGen::TerrainCount || sn_GetNetState() == nCLIENT )
    {
        return 0;
    }
    static gCityGen::Zone zone;
    static int terrain = -1, seed = 0;
    if ( terrain != sg_terrain || seed != sg_terrainSeed )
    {
        terrain = sg_terrain;
        seed = sg_terrainSeed;
        zone = gCityGen::Generate( static_cast< gCityGen::Terrain >( terrain ), seed );
    }
    return &zone;
}

void gCity3D::ArenaColor( REAL rgb[3] )
{
    gSide3D::TeamColor( static_cast< gSide3D::Side >( sg_duel.on ? sg_duel.owner : gSide3D::None ), rgb );
    // not too dark
    for ( int i = 0; i < 3; ++i )
    {
        rgb[i] = REAL( .3 ) + REAL( .7 ) * rgb[i];
    }
}

REAL gCity3D::SizeFactor()
{
    return s_sizeFactor;
}

bool gCity3D::RoundEnd( eTeam const * winner )
{
    if ( winner )
    {
        ++sg_duel.wins[ winner->NumHumanPlayers() > 0 ? 0 : 1 ];
    }
    if ( !sg_duel.Over() )
    {
        tOutput message;
        message.SetTemplateParameter( 1, sg_duel.wins[0] );
        message.SetTemplateParameter( 2, sg_duel.wins[1] );
        message << "$city3d_score";
        sn_CenterMessage( message );
    }
    return sg_duel.Over();
}

void gCity3D::Crash( eCoord const & pos, eCoord const & dir, REAL z, rColor const & color )
{
    if ( !sg_duel.on || z < -.5 )
    {
        return;
    }
    std::vector< std::string > marks = Parts( sg_marks );
    size_t here = 1;
    for ( size_t i = marks.size(); i > 0; --i )
    {
        Mark mark;
        if ( ReadMark( marks[ i - 1 ], mark ) == sg_duel.where && ++here > s_marks )
        {
            marks.erase( marks.begin() + ( i - 1 ) );
        }
    }
    REAL const scale = 1 / gArena::GetSizeMultiplier();
    // (not inside of the wall that was hit)
    eCoord const place = ( pos - dir * REAL( .5 ) ) * scale;
    auto digit = []( REAL part ) { return std::max( 0, std::min( 15, int( part * 15 + .5 ) ) ); };
    char text[80];
    std::snprintf( text, sizeof( text ), "%d,%d,%d,%d,%x%x%x", sg_duel.where, int( place.x + .5 ), int( place.y + .5 ), int( z + .5 ),
                   digit( color.r_ ), digit( color.g_ ), digit( color.b_ ) );
    marks.push_back( text );
    sg_marks = Join( marks );
}

std::vector< gCity3D::Mark > gCity3D::Marks()
{
    std::vector< Mark > marks;
    for ( std::string const & text: Parts( sg_marks ) )
    {
        Mark mark;
        if ( sg_duel.on && ReadMark( text, mark ) == sg_duel.where )
        {
            marks.push_back( mark );
        }
    }
    return marks;
}

#ifndef DEDICATED

namespace
{
    void Tell( int kind, int side, int zone )
    {
        std::vector< std::string > news = Parts( sg_news );
        char text[40];
        std::snprintf( text, sizeof( text ), "%d,%d,%d", kind, side, zone );
        news.push_back( text );
        while ( news.size() > s_news )
        {
            news.erase( news.begin() );
        }
        sg_news = Join( news );
    }

    int Random( int count )
    {
        return tRandomizer::GetInstance().Get( count );
    }

    bool Neighbours( int a, int b )
    {
        return std::abs( a % 3 - b % 3 ) + std::abs( a / 3 - b / 3 ) == 1;
    }

    tString ZoneName( int zone )
    {
        char key[32];
        std::snprintf( key, sizeof( key ), "$city3d_zone_%d", zone );
        return tString( tOutput( key ) );
    }

    tString SideName( int side )
    {
        return tString( tOutput( gSide3D::Name( static_cast< gSide3D::Side >( side ) ) ) );
    }

    tString sg_saved;
    tConfItem< tString > sg_savedConf( "CITY_3D", sg_saved );

    class War
    {
    public:
        bool on = false;
        unsigned int seed = 1;
        int side = gSide3D::Blue;
        int owners[ s_zones ];
        int riders[ s_zones ];      // those hired by the player do not count the player
        int from = -1, to = -1;     // an attack on a zone of the player

        void Begin( int side_ )
        {
            on = true;
            side = side_;
            seed = 1 + Random( 1000000 );
            std::copy( s_owners, s_owners + s_zones, owners );
            NewRiders();
            from = to = -1;
            sg_marks = sg_news = "";
            Save();
        }

        void End()
        {
            on = false;
            Save();
        }

        // "seed,side,owners,from,to,riders"; owners and riders are digits, owner 0: neutral
        void Save() const
        {
            char text[80] = "-";
            if ( on )
            {
                char digits[ s_zones + 1 ] = {}, more[ s_zones + 1 ] = {};
                for ( int i = 0; i < s_zones; ++i )
                {
                    digits[i] = '1' + owners[i];
                    more[i] = '0' + riders[i];
                }
                std::snprintf( text, sizeof( text ), "%u,%d,%s,%d,%d,%s", seed, side, digits, from, to, more );
            }
            sg_saved = text;
            st_SaveConfig();
        }

        void Load()
        {
            on = false;
            char digits[ s_zones + 1 ] = {}, more[ s_zones + 1 ] = {};
            if ( std::sscanf( sg_saved.c_str(), "%u,%d,%9[0-4],%d,%d,%9[0-4]", &seed, &side, digits, &from, &to, more ) < 5 ||
                 std::string( digits ).size() != size_t( s_zones ) || side < 0 || side >= gSide3D::Count )
            {
                return;
            }
            for ( int i = 0; i < s_zones; ++i )
            {
                owners[i] = digits[i] - '1';
            }
            // (wars from before there were riders have none saved)
            NewRiders();
            for ( int i = 0; std::string( more ).size() == size_t( s_zones ) && i < s_zones; ++i )
            {
                riders[i] = owners[i] == side ? std::min( s_hired, more[i] - '0' ) : std::max( 1, more[i] - '0' );
            }
            if ( from < 0 || to < 0 || from >= s_zones || to >= s_zones || owners[ to ] != side || owners[ from ] == side || owners[ from ] < 0 )
            {
                from = to = -1;
            }
            on = true;
        }

        int Count( int who ) const
        {
            return std::count( owners, owners + s_zones, who );
        }

        bool Attacked() const { return to >= 0; }
        bool Won() const { return Count( side ) == s_zones; }
        bool Lost() const { return Count( side ) == 0; }

        // the price of one more rider in a zone; -1: it is full
        int Price( int zone ) const
        {
            return riders[ zone ] >= s_hired ? -1 : 20 + 10 * riders[ zone ];
        }

        // a zone changes hands, those who were there leave
        void Take( int zone, int who )
        {
            owners[ zone ] = who;
            riders[ zone ] = who == side ? 0 : 1;
        }

        // a zone of the player next to it, where challenges come from; -1: there is none
        int Base( int zone ) const
        {
            int best = -1;
            for ( int i = 0; i < s_zones; ++i )
            {
                // the one with the most riders, or the one that would be missed the least
                if ( owners[i] == side && Neighbours( i, zone ) &&
                     ( best < 0 || riders[i] > riders[ best ] || ( riders[i] == riders[ best ] && Links( i ) < Links( best ) ) ) )
                {
                    best = i;
                }
            }
            return best;
        }

        bool MayChallenge( int zone ) const
        {
            return owners[ zone ] != side && Base( zone ) >= 0;
        }

        gCityGen::Zone Make( int zone ) const
        {
            return gCityGen::Generate( s_terrains[ zone ], seed + zone * 101 );
        }

        // one of the other sides attacks somewhere; news: what happened
        void OthersMove( std::vector< tString > & news )
        {
            std::vector< int > sides;
            for ( int i = 0; i < gSide3D::Count; ++i )
            {
                if ( i != side && Count( i ) > 0 )
                {
                    sides.push_back( i );
                }
            }
            if ( sides.empty() )
            {
                return;
            }
            // everybody gets riders for the zones that need them the most
            for ( int other: sides )
            {
                int weakest = -1;
                for ( int i = 0; i < s_zones; ++i )
                {
                    if ( owners[i] == other && ( weakest < 0 || riders[i] < riders[ weakest ] ) )
                    {
                        weakest = i;
                    }
                }
                if ( riders[ weakest ] < s_rivals && Random( 100 ) < 60 )
                {
                    ++riders[ weakest ];
                }
            }

            int const who = sides[ Random( sides.size() ) ];
            std::vector< std::pair< int, int > > borders;
            for ( int a = 0; a < s_zones; ++a )
            {
                for ( int b = 0; b < s_zones; ++b )
                {
                    if ( owners[a] == who && owners[b] != who && Neighbours( a, b ) )
                    {
                        borders.push_back( std::make_pair( a, b ) );
                    }
                }
            }
            std::pair< int, int > const border = borders[ Random( borders.size() ) ];
            tOutput message;
            message.SetTemplateParameter( 1, SideName( who ) );
            message.SetTemplateParameter( 2, ZoneName( border.second ) );
            if ( owners[ border.second ] == side )
            {
                from = border.first;
                to = border.second;
                message << "$city3d_news_attack";
            }
            else if ( Random( 100 ) < 50 + 15 * ( riders[ border.first ] - riders[ border.second ] ) )
            {
                Take( border.second, who );
                Tell( 1, who, border.second );
                message << "$city3d_news_took";
            }
            else
            {
                Tell( owners[ border.second ] < 0 ? 3 : 2, owners[ border.second ], border.second );
                message << "$city3d_news_failed";
            }
            news.push_back( tString( message ) );
        }

    private:
        void NewRiders()
        {
            for ( int i = 0; i < s_zones; ++i )
            {
                riders[i] = owners[i] == side ? 0 : owners[i] < 0 ? 2 : 1;
            }
        }

        int Links( int zone ) const
        {
            int links = 0;
            for ( int i = 0; i < s_zones; ++i )
            {
                links += owners[i] == side && Neighbours( i, zone );
            }
            return links;
        }
    } sg_war;

    // the city from above, with a panel that tells about the marked zone
    class CityScreen: public gScreen3D
    {
    public:
        enum Choice { Back, Fight, Restart };

        CityScreen( War & war, std::vector< gCityGen::Zone > const & zones, std::vector< tString > const & news, int marked )
        : war_( war ), zones_( zones ), news_( news ), marked_( marked )
        {
            begin_ = tSysTimeFloat();
        }

        Choice choice = Back;
        int Marked() const { return marked_; }

    protected:
        void Draw() override
        {
            double const now = tSysTimeFloat();
            Flat();
            Box( -1, -1, 1, 1, Tint{ .01f, .02f, .05f }, .97f, .9f );
            City( now );
            Flat();
            Panel( now );
            glColor4f( 1, 1, 1, 1 );
        }

        void Key( SDL_Keycode key ) override
        {
            int x = marked_ % 3, y = marked_ / 3;
            switch ( key )
            {
            case SDLK_LEFT:  x = std::max( 0, x - 1 ); break;
            case SDLK_RIGHT: x = std::min( 2, x + 1 ); break;
            case SDLK_UP:    y = std::min( 2, y + 1 ); break;
            case SDLK_DOWN:  y = std::max( 0, y - 1 ); break;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
            case SDLK_SPACE:
                Main();
                return;
            case SDLK_c:
                Hire();
                return;
            case SDLK_n:
                Pick( Restart );
                return;
            default:
                return;
            }
            Mark( y * 3 + x );
        }

        void Tap( float x, float y, bool down ) override
        {
            int touched = None;
            if ( InMain( x, y ) )
            {
                touched = MainButton;
            }
            else if ( InHire( x, y ) )
            {
                touched = HireButton;
            }
            else if ( InRestart( x, y ) )
            {
                touched = RestartButton;
            }
            else
            {
                for ( int i = 0; i < s_zones; ++i )
                {
                    if ( InZone( i, x, y ) )
                    {
                        touched = i;
                    }
                }
            }

            if ( down )
            {
                touched_ = touched;
                if ( touched >= 0 )
                {
                    Mark( touched );
                }
                return;
            }
            if ( touched == touched_ )
            {
                if ( touched == MainButton )
                {
                    Main();
                }
                else if ( touched == HireButton )
                {
                    Hire();
                }
                else if ( touched == RestartButton )
                {
                    Pick( Restart );
                }
            }
            touched_ = None;
        }

    private:
        enum { None = -1, MainButton = -2, RestartButton = -3, HireButton = -4 };

        // ---- the view: the middle of the city, in zones; tilted, a bit to the left
        static float Tilt() { return .75f; }
        static float Distance() { return 5.2f; }
        static float Focus() { return 3.05f; }
        static float ShiftX() { return -.33f; }
        static float ShiftY() { return -.06f; }

        // where a point is on the screen
        static void Project( float x, float y, float z, float & sx, float & sy )
        {
            float const c = std::cos( Tilt() ), s = std::sin( Tilt() );
            float const up = y * c + z * s, away = Distance() + y * s - z * c;
            sx = ShiftX() + Focus() * x / away / Aspect();
            sy = ShiftY() + Focus() * up / away;
        }

        bool InZone( int zone, float x, float y ) const
        {
            float px[4], py[4];
            for ( int i = 0; i < 4; ++i )
            {
                Project( ZoneX( zone ) + ( i == 1 || i == 2 ? .5f : -.5f ), ZoneY( zone ) + ( i >= 2 ? .5f : -.5f ), 0, px[i], py[i] );
            }
            for ( int i = 0; i < 4; ++i )
            {
                int const j = ( i + 1 ) % 4;
                if ( ( px[j] - px[i] ) * ( y - py[i] ) - ( py[j] - py[i] ) * ( x - px[i] ) < 0 )
                {
                    return false;
                }
            }
            return true;
        }

        static float ZoneX( int zone ) { return ( zone % 3 - 1 ) * 1.06f; }
        static float ZoneY( int zone ) { return ( zone / 3 - 1 ) * 1.06f; }

        void Mark( int zone )
        {
            marked_ = zone;
            asked_ = false;
        }

        // what the big button does with the marked zone
        enum Action { Nothing, Challenge, Defend, NewWar };
        Action Possible() const
        {
            if ( war_.Won() || war_.Lost() )
            {
                return NewWar;
            }
            if ( war_.Attacked() )
            {
                return Defend;
            }
            return war_.MayChallenge( marked_ ) ? Challenge : Nothing;
        }

        // where riders would be hired: in the marked zone, or where the player would ride from
        int HireZone() const
        {
            if ( war_.Won() || war_.Lost() )
            {
                return -1;
            }
            if ( war_.owners[ marked_ ] == war_.side )
            {
                return marked_;
            }
            return war_.Attacked() ? war_.to : war_.Base( marked_ );
        }

        void Hire()
        {
            int const zone = HireZone(), price = zone < 0 ? -1 : war_.Price( zone );
            if ( price < 0 || price > sg_units )
            {
                return;
            }
            sg_units -= price;
            ++war_.riders[ zone ];
            war_.Save();
        }

        void Main()
        {
            switch ( Possible() )
            {
            case Nothing:
                break;
            case NewWar:
                choice = Restart;
                Close();
                break;
            default:
                choice = Fight;
                Close();
            }
        }

        void Pick( Choice what )
        {
            // giving up a war takes a second touch
            if ( !asked_ )
            {
                asked_ = true;
                return;
            }
            choice = what;
            Close();
        }

        static float PanelLeft() { return .33f; }
        static bool InMain( float x, float y ) { return x > PanelLeft() + .02f && y > -.68f && y < -.38f; }
        static bool InHire( float x, float y ) { return x > PanelLeft() + .02f && y > -.33f && y < -.03f; }
        static bool InRestart( float x, float y ) { return x > PanelLeft() + .02f && y < -.78f; }

        static Tint Color( int side, float white = 0 )
        {
            REAL rgb[3];
            gSide3D::TeamColor( static_cast< gSide3D::Side >( side ), rgb );
            return Tint{ white + ( 1 - white ) * float( rgb[0] ), white + ( 1 - white ) * float( rgb[1] ), white + ( 1 - white ) * float( rgb[2] ) };
        }

        // a quad in the scene
        static void Quad( float const p[4][3], Tint const & c, float shade, float alpha = 1 )
        {
            for ( int i: { 0, 1, 2, 0, 2, 3 } )
            {
                glColor4f( c.r * shade, c.g * shade, c.b * shade, alpha );
                glVertex3f( p[i][0], p[i][1], p[i][2] );
            }
        }

        static void Top( float x0, float y0, float x1, float y1, float z, Tint const & c, float shade, float alpha = 1 )
        {
            float const p[4][3] = { { x0, y0, z }, { x1, y0, z }, { x1, y1, z }, { x0, y1, z } };
            Quad( p, c, shade, alpha );
        }

        static void Block( float x0, float y0, float x1, float y1, float z0, float z1, Tint const & c, float shade )
        {
            float const south[4][3] = { { x0, y0, z0 }, { x1, y0, z0 }, { x1, y0, z1 }, { x0, y0, z1 } };
            float const west[4][3]  = { { x0, y0, z0 }, { x0, y1, z0 }, { x0, y1, z1 }, { x0, y0, z1 } };
            float const east[4][3]  = { { x1, y0, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x1, y0, z1 } };
            // (the view is from the south, the north sides never show)
            Quad( south, c, shade * .45f );
            Quad( west, c, shade * .32f );
            Quad( east, c, shade * .32f );
            Top( x0, y0, x1, y1, z1, c, shade * .8f );
        }

        void DrawZone( int index, double now ) const
        {
            gCityGen::Zone const & zone = zones_[ index ];
            int const owner = war_.owners[ index ];
            bool const marked = index == marked_, attacked = war_.to == index;
            Tint const base = Color( owner, owner < 0 ? 0 : .12f ), white = { 1, 1, 1 };
            float const left = ZoneX( index ) - .5f, bottom = ZoneY( index ) - .5f, cell = 1.0f / zone.size;
            float const lift = marked ? .05f : 0;
            float pulse = .5f + .5f * std::sin( now * 4 );
            float shade = marked ? 1.15f : 1;
            if ( attacked )
            {
                shade *= .6f + .6f * pulse;
            }

            // the plate, with a bright edge
            Block( left, bottom, left + 1, bottom + 1, -.06f, lift, base, shade * .55f );
            float const edge = marked ? .03f : .012f;
            Tint const & line = marked ? white : base;
            float const glow = marked ? .7f + .3f * pulse : 1;
            float const z = lift + .002f;
            Top( left, bottom, left + 1, bottom + edge, z, line, glow );
            Top( left, bottom + 1 - edge, left + 1, bottom + 1, z, line, glow );
            Top( left, bottom + edge, left + edge, bottom + 1 - edge, z, line, glow );
            Top( left + 1 - edge, bottom + edge, left + 1, bottom + 1 - edge, z, line, glow );

            float const meters = 1 / 190.0f;    // not to scale, a bit higher
            for ( int y = zone.size - 1; y >= 0; --y )
            {
                for ( int x = 0; x < zone.size; ++x )
                {
                    gCityGen::Cell const & c = zone.At( x, y );
                    float const x0 = left + x * cell, y0 = bottom + y * cell, x1 = x0 + cell, y1 = y0 + cell;
                    float const m = cell * .5f;
                    float const floor = 5 * meters, high = lift + c.floor * floor, low = high - floor + .003f;
                    switch ( c.kind )
                    {
                    case gCityGen::Tower:
                        Block( x0, y0, x1, y1, lift, lift + c.height * meters, base, shade );
                        break;
                    case gCityGen::Roof:
                        Block( x0, y0, x1, y1, lift, high, Color( owner, .3f + .2f * c.floor ), shade );
                        break;
                    case gCityGen::Ramp:
                    {
                        // corners from the south west on, and which of them are up
                        bool const up[4] = { c.side == 2 || c.side == 3, c.side == 2 || c.side == 1, c.side == 0 || c.side == 1, c.side == 0 || c.side == 3 };
                        float const p[4][3] =
                        {
                            { x0, y0, up[0] ? high : low }, { x1, y0, up[1] ? high : low }, { x1, y1, up[2] ? high : low }, { x0, y1, up[3] ? high : low },
                        };
                        Quad( p, Color( owner, .8f ), shade * .75f );
                        break;
                    }
                    default:
                        break;
                    }
                    for ( int deck = 1; deck <= 2; ++deck )
                    {
                        if ( c.decks & deck )
                        {
                            float const w = m * ( 1 - zone.DeckWidth( x, y, deck, true ) ), h = m * ( 1 - zone.DeckWidth( x, y, deck, false ) ), top = lift + deck * floor;
                            Block( x0 + w, y0 + h, x1 - w, y1 - h, top - .012f, top, Color( owner, .3f + .2f * deck ), shade );
                        }
                    }
                }
            }
            if ( s_terrains[ index ] == gCityGen::Plaza )
            {
                float const a = 1.9f * cell, b = .8f * cell, mx = left + .5f, my = bottom + .5f;
                Top( mx - a, my - a, mx + a, my + a, z, base, shade * .38f );
                Top( mx - b, my - b, mx + b, my + b, z + .001f, base, shade * .2f );
            }
        }

        static float ParkX( int zone, int rider ) { return ZoneX( zone ) - .37f + .245f * rider; }
        static float ParkY( int zone ) { return ZoneY( zone ) - .385f; }

        void City( double now )
        {
            glClear( GL_DEPTH_BUFFER_BIT );
            glEnable( GL_DEPTH_TEST );
            glDepthMask( GL_TRUE );
            ProjMatrix();
            glPushMatrix();
            IdentityMatrix();
            glTranslatef( ShiftX(), ShiftY(), 0 );
            float const nearest = .5f, y = nearest / Focus(), x = y * Aspect();
            glFrustum( -x, x, -y, y, nearest, 20 );
            ModelMatrix();
            glPushMatrix();
            IdentityMatrix();
            glTranslatef( 0, 0, -Distance() );
            glRotatef( -Tilt() * 180 / M_PI, 1, 0, 0 );

            glBegin( GL_TRIANGLES );
            for ( int i = s_zones - 1; i >= 0; --i )
            {
                DrawZone( i, now );
            }
            glEnd();

            // the riders in every zone, parked in front of it
            glDisable( GL_DEPTH_TEST );
            glBegin( GL_TRIANGLES );
            for ( int i = 0; i < s_zones; ++i )
            {
                Tint const c = Color( war_.owners[i], .3f );
                for ( int j = 0; j < war_.riders[i]; ++j )
                {
                    // a dark spot in a ring of light
                    float const x = ParkX( i, j ), y = ParkY( i ), z = .07f;
                    for ( int k = 0; k < 16; ++k )
                    {
                        float const a = k * float( M_PI ) / 8, b = a + float( M_PI ) / 8;
                        for ( int part = 0; part < 2; ++part )
                        {
                            float const r = part ? .098f : .112f;
                            glColor4f( part ? .01f : c.r, part ? .02f : c.g, part ? .05f : c.b, .95f );
                            glVertex3f( x, y, z );
                            glVertex3f( x + r * std::cos( a ), y + r * std::sin( a ), z );
                            glVertex3f( x + r * std::cos( b ), y + r * std::sin( b ), z );
                        }
                    }
                }
            }
            glEnd();
            glEnable( GL_DEPTH_TEST );
            glClear( GL_DEPTH_BUFFER_BIT );
            for ( int i = 0; i < s_zones; ++i )
            {
                Tint const c = Color( war_.owners[i], .15f );
                gRealColor color;
                color.r_ = c.r;
                color.g_ = c.g;
                color.b_ = c.b;
                for ( int j = 0; j < war_.riders[i]; ++j )
                {
                    glPushMatrix();
                    glTranslatef( ParkX( i, j ), ParkY( i ) - .04f, .075f );
                    glRotatef( 205, 0, 0, 1 );
                    glScalef( .14f, .14f, .14f );
                    glTranslatef( .3f, 0, 0 );
                    sg_RenderCycleModel3D( color, 0 );
                    glPopMatrix();
                }
            }
            glDisable( GL_TEXTURE_2D );
            glDisable( GL_CULL_FACE );

            // where an attack goes
            if ( war_.Attacked() || Possible() == Challenge )
            {
                int const from = war_.Attacked() ? war_.from : war_.Base( marked_ ), to = war_.Attacked() ? war_.to : marked_;
                Tint const c = Color( war_.owners[ from ], .5f );
                float const dx = ZoneX( to ) - ZoneX( from ), dy = ZoneY( to ) - ZoneY( from );
                glDisable( GL_DEPTH_TEST );
                glBegin( GL_TRIANGLES );
                for ( int i = 0; i < 3; ++i )
                {
                    float const at = .22f + .2f * i + .1f * std::fmod( now, 1 ), mx = ZoneX( from ) + dx * at, my = ZoneY( from ) + dy * at, w = .14f, l = .12f;
                    glColor4f( c.r, c.g, c.b, .9f );
                    glVertex3f( mx - dy * w, my + dx * w, .2f );
                    glVertex3f( mx + dy * w, my - dx * w, .2f );
                    glVertex3f( mx + dx * l, my + dy * l, .2f );
                }
                glEnd();
            }

            ModelMatrix();
            glPopMatrix();
            ProjMatrix();
            glPopMatrix();
            ModelMatrix();
        }

        void Panel( double now )
        {
            Tint const white = { 1, 1, 1 }, gray = { .72f, .78f, .86f };
            float const left = PanelLeft(), x = ( left + 1 ) / 2, width = ( 1 - left ) * .9f;
            Box( left, -1, 1, 1, Tint{ .04f, .07f, .13f }, .92f );

            // who holds how much
            tOutput units;
            units.SetTemplateParameter( 1, sg_units );
            units << "$city3d_units";
            Text( x, .88f, .14f, units, Tint{ 1, .85f, .35f }, 0, width );
            float at = left + ( 1 - left ) * .05f;
            for ( int i = -1; i < gSide3D::Count; ++i )
            {
                float const w = ( 1 - left ) * .9f * war_.Count( i ) / s_zones;
                Box( at, .73f, at + w, .78f, Color( i ), 1 );
                at += w;
            }

            // the marked zone
            int const owner = war_.owners[ marked_ ];
            Text( x, .61f, .15f, ZoneName( marked_ ), white, 0, width );
            char key[32];
            std::snprintf( key, sizeof( key ), "$city3d_terrain_%d", s_terrains[ marked_ ] );
            float y = Lines( x, .52f, .085f, tOutput( key ), gray, width );
            tOutput holder;
            holder.SetTemplateParameter( 1, SideName( owner ) );
            holder << ( owner == war_.side ? "$city3d_yours" : "$city3d_holder" );
            Text( x, y - .07f, .1f, holder, Color( owner, .35f ), 0, width );

            // how many ride
            Action const action = Possible();
            int const hireZone = HireZone();
            tOutput riders;
            if ( owner != war_.side && action == Challenge )
            {
                riders.SetTemplateParameter( 1, 1 + war_.riders[ hireZone ] );
                riders.SetTemplateParameter( 2, war_.riders[ marked_ ] );
                riders << "$city3d_against";
            }
            else if ( action == Defend && marked_ == war_.to )
            {
                riders.SetTemplateParameter( 1, 1 + war_.riders[ marked_ ] );
                riders.SetTemplateParameter( 2, war_.riders[ war_.from ] );
                riders << "$city3d_against";
            }
            else
            {
                riders.SetTemplateParameter( 1, war_.riders[ marked_ ] );
                riders << "$city3d_riders";
            }
            Text( x, y - .2f, .1f, riders, white, 0, width );

            // hiring
            if ( hireZone >= 0 )
            {
                int const price = war_.Price( hireZone );
                bool const can = price >= 0 && price <= sg_units;
                Tint const c = can ? Tint{ .85f, .6f, .1f } : Tint{ .25f, .28f, .34f };
                Box( left + .03f, -.33f, .97f, -.03f, c, .55f, .75f );
                Frame( left + .03f, -.33f, .97f, -.03f, can ? white : gray, can ? .7f : .3f, .003f );
                if ( price < 0 )
                {
                    Text( x, -.18f, .09f, tOutput( "$city3d_hire_full" ), gray, 0, width * .9f );
                }
                else
                {
                    tOutput cost;
                    cost.SetTemplateParameter( 1, price );
                    cost << "$city3d_price";
                    Text( x, -.12f, .11f, tOutput( "$city3d_hire" ), can ? white : gray, 0, width * .9f );
                    Text( x, -.25f, .085f, cost, can ? Tint{ 1, .9f, .5f } : gray, 0, width * .9f );
                }
            }

            // the big button
            char const * const labels[] = { "", "$city3d_challenge", "$city3d_defend", "$city3d_again" };
            if ( action != Nothing )
            {
                float const pulse = .5f + .5f * std::sin( now * 3 );
                Tint const c = Color( war_.side, .1f );
                Box( left + .03f, -.68f, .97f, -.38f, c, .5f + .15f * pulse, .75f + .15f * pulse );
                Frame( left + .03f, -.68f, .97f, -.38f, white, .8f, .004f );
                Text( x, -.53f, .17f, tOutput( labels[ action ] ), white, 0, width * .9f );
            }
            else
            {
                Lines( x, -.46f, .08f, tOutput( owner == war_.side ? "$city3d_hint" : "$city3d_far" ), gray, width );
            }

            // giving up
            if ( action != NewWar )
            {
                Text( x, -.88f, .08f, tOutput( asked_ ? "$city3d_restart_sure" : "$city3d_restart" ), asked_ ? Tint{ 1, .5f, .4f } : gray, 0, width );
            }

            // what happened, above the city
            float const mapX = ( left - 1 ) / 2, mapWidth = ( left + 1 ) * .94f;
            if ( war_.Won() || war_.Lost() )
            {
                Text( mapX, .86f, .19f, tOutput( war_.Won() ? "$city3d_won" : "$city3d_lost" ), Color( war_.side, .5f ), 0, mapWidth * .75f );
            }
            else
            {
                for ( size_t i = 0; i < news_.size(); ++i )
                {
                    // one after the other
                    float const alpha = std::max( 0.0, std::min( 1.0, ( now - begin_ - i * .7 ) * 3 ) );
                    Text( mapX + ( i ? 0 : .12f ), .9f - i * .12f, .1f, news_[i].c_str(), i ? gray : white, 0, mapWidth * ( i ? 1 : .72f ), alpha );
                }
            }
        }

        War & war_;
        std::vector< gCityGen::Zone > const & zones_;
        std::vector< tString > const & news_;
        int marked_;
        int touched_ = None;
        bool asked_ = false;
        double begin_ = 0;
    };

    // plays a duel in a zone. 1: won, -1: lost, 0: the player left
    int PlayDuel( War const & war, gCityGen::Zone const & zone, int where, int mine, int theirs )
    {
        sg_duel = Duel();
        sg_duel.on = true;
        sg_duel.zone = zone;
        sg_duel.where = where;
        sg_duel.owner = war.owners[ where ];
        sg_duel.riders[0] = 1 + war.riders[ mine ];
        sg_duel.riders[1] = std::max( 1, war.riders[ theirs ] );
        int const rival = war.owners[ theirs ];
        gSide3D::StartDuel( static_cast< gSide3D::Side >( war.side ), static_cast< gSide3D::Side >( rival ) );
        sg_CityDuel();
        gSide3D::EndDuel();
        sg_duel.on = false;
        return !sg_duel.Over() ? 0 : sg_duel.wins[0] > sg_duel.wins[1] ? 1 : -1;
    }

    tString News( char const * key, int side, int zone )
    {
        tOutput message;
        message.SetTemplateParameter( 1, SideName( side ) );
        message.SetTemplateParameter( 2, ZoneName( zone ) );
        message << key;
        return tString( message );
    }
}

std::vector< gCity3D::Page > gCity3D::Pages()
{
    std::vector< Page > pages;
    if ( !sg_duel.on )
    {
        return pages;
    }
    auto add = [&]( int side, tString const & text )
    {
        Page page;
        page.text = text;
        gSide3D::TeamColor( static_cast< gSide3D::Side >( side ), page.rgb );
        for ( REAL & part: page.rgb )
        {
            part = REAL( .15 ) + REAL( .85 ) * part;
        }
        pages.push_back( page );
    };
    add( sg_duel.owner, News( sg_duel.owner < 0 ? "$city3d_screen_free" : "$city3d_screen_zone", sg_duel.owner, sg_duel.where ) );
    if ( sg_duel.wins[0] + sg_duel.wins[1] > 0 )
    {
        tOutput score;
        score.SetTemplateParameter( 1, sg_duel.wins[0] );
        score.SetTemplateParameter( 2, sg_duel.wins[1] );
        score << "$city3d_score";
        add( gSide3D::None, tString( score ) );
    }
    std::vector< std::string > const news = Parts( sg_news );
    for ( size_t i = news.size(); i > 0; --i )
    {
        int kind = 0, side = 0, zone = 0;
        if ( std::sscanf( news[ i - 1 ].c_str(), "%d,%d,%d", &kind, &side, &zone ) == 3 && kind >= 1 && kind <= 3 && side >= -1 && side < gSide3D::Count &&
             zone >= 0 && zone < s_zones )
        {
            add( side, News( kind == 1 ? "$city3d_screen_took" : kind == 2 ? "$city3d_screen_kept" : "$city3d_screen_free", side, zone ) );
        }
    }
    return pages;
}

void gCity3D::Play()
{
    War & war = sg_war;
    war.Load();
    std::vector< tString > news;
    std::vector< gCityGen::Zone > zones;
    int marked = -1;

    while ( uMenu::quickexit == uMenu::QuickExit_Off )
    {
        if ( !war.on )
        {
            if ( !gSide3D::Choose() )
            {
                return;
            }
            war.Begin( gSide3D::Picked() );
            zones.clear();
            marked = -1;
            news.assign( 1, tString( tOutput( "$city3d_news_begin" ) ) );
        }
        if ( zones.empty() )
        {
            for ( int i = 0; i < s_zones; ++i )
            {
                zones.push_back( war.Make( i ) );
            }
        }
        if ( war.Attacked() )
        {
            marked = war.to;
            if ( news.empty() )
            {
                news.push_back( News( "$city3d_news_attack", war.owners[ war.from ], war.to ) );
            }
        }
        else if ( marked >= 0 && !news.empty() && !war.MayChallenge( marked ) )
        {
            // after a duel, go on where the player can
            marked = -1;
        }
        for ( int i = 0; marked < 0 && i < s_zones; ++i )
        {
            if ( war.MayChallenge( i ) )
            {
                marked = i;
            }
        }

        CityScreen screen( war, zones, news, std::max( 0, marked ) );
        screen.Show();
        marked = screen.Marked();
        news.clear();
        if ( screen.choice == CityScreen::Back )
        {
            return;
        }
        if ( screen.choice == CityScreen::Restart )
        {
            war.End();
            continue;
        }

        bool const defends = war.Attacked();
        int const where = defends ? war.to : marked;
        int const other = defends ? war.from : war.Base( where );  // the zone the challenger comes from
        int const rival = war.owners[ defends ? other : where ];
        int const result = PlayDuel( war, zones[ where ], where, defends ? where : other, defends ? other : where );
        if ( result == 0 )
        {
            // left: nothing changes, an attack still waits
            continue;
        }

        if ( result > 0 )
        {
            // the zone that was attacked, or the one the attack came from
            int const taken = defends ? other : where;
            war.Take( taken, war.side );
            Tell( defends ? 2 : 1, war.side, where );
            if ( defends )
            {
                news.push_back( News( "$city3d_news_defended", rival, taken ) );
            }
            else
            {
                news.push_back( News( "$city3d_news_won", rival, taken ) );
            }
        }
        else if ( rival == gSide3D::None )
        {
            Tell( 3, rival, where );
            news.push_back( News( "$city3d_news_neutral", rival, where ) );
        }
        else
        {
            int const lost = defends ? where : other;
            war.Take( lost, rival );
            Tell( 1, rival, lost );
            news.push_back( News( "$city3d_news_lost", rival, lost ) );
        }
        war.from = war.to = -1;
        if ( !war.Won() && !war.Lost() )
        {
            war.OthersMove( news );
        }
        war.Save();
    }
}
#endif
