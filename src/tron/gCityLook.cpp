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

#include "gCityLook.h"

#include "tConfiguration.h"

static bool sg_lights = true;
static tConfItem< bool > sg_lightsConf( "CITY_LIGHTS_3D", sg_lights );

bool & gCityLook::Lights()
{
    return sg_lights;
}

#ifdef DEDICATED

void gCityLook::Build( gCityGen::Zone const *, REAL, REAL const * ) {}

#else

#include "rSDL.h"

#include "eFloor.h"
#include "eAdvWall.h"
#include "eCamera.h"
#include "ePlayer.h"
#include "eTimer.h"
#include "gCity3D.h"
#include "gCycle.h"
#include "gSeedRandom.h"
#include "gWall.h"
#include "rRender.h"
#include "rScreen.h"
#include "rTexture.h"
#include "tSysTime.h"

#include <algorithm>
#include <cmath>
#include <string>

extern tList< eWallRim > se_rimWalls;
extern void (*se_cityHook3D)( eCamera const * cam ); // from eDisplay.cpp
extern bool (*se_cityZonesHook3D)( eCamera const * cam ); // and this one too

namespace
{
    int const s_styles = 3;             // kinds of buildings
    int const s_bays = 8, s_floors = 16, s_tile = 32;   // windows in a texture, and pixels of each
    REAL const s_floor = 3;             // meters, also the width of a window with the wall around it
    int const s_pages = 6;              // of the news

    struct Rgb
    {
        float r, g, b;
        Rgb operator*( float f ) const { return Rgb{ r * f, g * f, b * f }; }
        Rgb operator+( Rgb const & o ) const { return Rgb{ r + o.r, g + o.g, b + o.b }; }
    };

    unsigned char Byte( float f )
    {
        return static_cast< unsigned char >( std::max( 0.f, std::min( 255.f, f * 255 ) ) );
    }

    // a picture that is painted here, with all its smaller versions. Row 0 is at the bottom
    class Picture: public rISurfaceTexture
    {
    public:
        Picture( int width, int height )
        : rISurfaceTexture( rTextureGroups::TEX_WALL, 1, 0, true )
        {
            for ( ;; )
            {
                levels_.push_back( Level{ width, height, std::vector< unsigned char >( width * height * 4, 255 ) } );
                if ( width == 1 && height == 1 )
                {
                    break;
                }
                width = std::max( 1, width / 2 );
                height = std::max( 1, height / 2 );
            }
        }

        void Dot( int x, int y, Rgb const & c )
        {
            unsigned char * p = &levels_[0].pixels[ ( y * levels_[0].width + x ) * 4 ];
            p[0] = Byte( c.r );
            p[1] = Byte( c.g );
            p[2] = Byte( c.b );
        }

        // from x0, y0 up to but not with x1, y1
        void Box( int x0, int y0, int x1, int y1, Rgb const & c )
        {
            for ( int y = y0; y < y1; ++y )
            {
                for ( int x = x0; x < x1; ++x )
                {
                    Dot( x, y, c );
                }
            }
        }

        // a part has been painted; its corners and sizes are multiples of its size
        void Changed( int x, int y, int width, int height )
        {
            for ( size_t i = 1; i < levels_.size(); ++i )
            {
                Level const & big = levels_[ i - 1 ];
                Level & small = levels_[i];
                int const sx = big.width / small.width, sy = big.height / small.height;
                int const x1 = std::min( small.width, ( ( x + width - 1 ) >> i ) + 1 ), y1 = std::min( small.height, ( ( y + height - 1 ) >> i ) + 1 );
                for ( int v = y >> i; v < y1; ++v )
                {
                    for ( int u = x >> i; u < x1; ++u )
                    {
                        for ( int c = 0; c < 4; ++c )
                        {
                            int sum = 0;
                            for ( int b = 0; b < sy; ++b )
                            {
                                for ( int a = 0; a < sx; ++a )
                                {
                                    sum += big.pixels[ ( ( v * sy + b ) * big.width + u * sx + a ) * 4 + c ];
                                }
                            }
                            small.pixels[ ( v * small.width + u ) * 4 + c ] = sum / ( sx * sy );
                        }
                    }
                }
            }
            if ( !Loaded() )
            {
                return;
            }
            Select();
            glPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
            for ( size_t i = 0; i < levels_.size() && ( width >> i ) && ( height >> i ); ++i )
            {
                int const w = width >> i, h = height >> i;
                part_.resize( w * h * 4 );
                for ( int row = 0; row < h; ++row )
                {
                    unsigned char const * from = &levels_[i].pixels[ ( ( ( y >> i ) + row ) * levels_[i].width + ( x >> i ) ) * 4 ];
                    std::copy( from, from + w * 4, &part_[ row * w * 4 ] );
                }
                glTexSubImage2D( GL_TEXTURE_2D, i, x >> i, y >> i, w, h, GL_RGBA, GL_UNSIGNED_BYTE, &part_[0] );
            }
            glPixelStorei( GL_UNPACK_ALIGNMENT, 4 );
        }

        void AllChanged()
        {
            Unload();
            Changed( 0, 0, levels_[0].width, levels_[0].height );
        }

    protected:
        void OnSelectCore() override
        {
            glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT );
            glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
            glPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
            for ( size_t i = 0; i < levels_.size(); ++i )
            {
                glTexImage2D( GL_TEXTURE_2D, i, GL_RGBA, levels_[i].width, levels_[i].height, 0, GL_RGBA, GL_UNSIGNED_BYTE, &levels_[i].pixels[0] );
            }
            glPixelStorei( GL_UNPACK_ALIGNMENT, 4 );
        }

    private:
        struct Level { int width, height; std::vector< unsigned char > pixels; };
        std::vector< Level > levels_;
        std::vector< unsigned char > part_;
    };

    // letters of five by seven dots, a row each from the top down
    struct Letter { char sign; unsigned char rows[7]; };
    Letter const s_letters[] =
    {
        { 'A', { 14, 17, 17, 31, 17, 17, 17 } }, { 'B', { 30, 17, 17, 30, 17, 17, 30 } }, { 'C', { 14, 17, 16, 16, 16, 17, 14 } },
        { 'D', { 30, 17, 17, 17, 17, 17, 30 } }, { 'E', { 31, 16, 16, 30, 16, 16, 31 } }, { 'F', { 31, 16, 16, 30, 16, 16, 16 } },
        { 'G', { 14, 17, 16, 23, 17, 17, 15 } }, { 'H', { 17, 17, 17, 31, 17, 17, 17 } }, { 'I', { 14, 4, 4, 4, 4, 4, 14 } },
        { 'J', { 7, 2, 2, 2, 2, 18, 12 } }, { 'K', { 17, 18, 20, 24, 20, 18, 17 } }, { 'L', { 16, 16, 16, 16, 16, 16, 31 } },
        { 'M', { 17, 27, 21, 21, 17, 17, 17 } }, { 'N', { 17, 17, 25, 21, 19, 17, 17 } }, { 'O', { 14, 17, 17, 17, 17, 17, 14 } },
        { 'P', { 30, 17, 17, 30, 16, 16, 16 } }, { 'Q', { 14, 17, 17, 17, 21, 18, 13 } }, { 'R', { 30, 17, 17, 30, 20, 18, 17 } },
        { 'S', { 15, 16, 16, 14, 1, 1, 30 } }, { 'T', { 31, 4, 4, 4, 4, 4, 4 } }, { 'U', { 17, 17, 17, 17, 17, 17, 14 } },
        { 'V', { 17, 17, 17, 17, 17, 10, 4 } }, { 'W', { 17, 17, 17, 21, 21, 21, 10 } }, { 'X', { 17, 17, 10, 4, 10, 17, 17 } },
        { 'Y', { 17, 17, 17, 10, 4, 4, 4 } }, { 'Z', { 31, 1, 2, 4, 8, 16, 31 } }, { '0', { 14, 17, 19, 21, 25, 17, 14 } },
        { '1', { 4, 12, 4, 4, 4, 4, 14 } }, { '2', { 14, 17, 1, 2, 4, 8, 31 } }, { '3', { 31, 2, 4, 2, 1, 17, 14 } },
        { '4', { 2, 6, 10, 18, 31, 2, 2 } }, { '5', { 31, 16, 30, 1, 1, 17, 14 } }, { '6', { 6, 8, 16, 30, 17, 17, 14 } },
        { '7', { 31, 1, 2, 4, 8, 8, 8 } }, { '8', { 14, 17, 17, 14, 17, 17, 14 } }, { '9', { 14, 17, 17, 15, 1, 2, 12 } },
        { ':', { 0, 4, 0, 0, 0, 4, 0 } }, { '-', { 0, 0, 0, 31, 0, 0, 0 } }, { '!', { 4, 4, 4, 4, 4, 0, 4 } },
        { '.', { 0, 0, 0, 0, 0, 0, 4 } }, { ',', { 0, 0, 0, 0, 0, 4, 8 } }, { '\'', { 4, 4, 0, 0, 0, 0, 0 } },
        { '\xa1', { 4, 0, 4, 4, 4, 4, 4 } },
    };

    // capital letters in latin1, whatever the text is in
    std::string Capitals( char const * text )
    {
        std::string out;
        for ( unsigned char const * p = reinterpret_cast< unsigned char const * >( text ); *p; ++p )
        {
            unsigned char c = *p;
            if ( ( c == 0xc2 || c == 0xc3 ) && ( p[1] & 0xc0 ) == 0x80 )
            {
                c = ( c & 3 ) << 6 | ( p[1] & 0x3f );
                ++p;
            }
            if ( ( c >= 'a' && c <= 'z' ) || c >= 0xe0 )
            {
                c -= 32;
            }
            out += static_cast< char >( c );
        }
        return out;
    }

    struct Vertex
    {
        float x, y, z, u, v;
        unsigned char color[4];
    };
    typedef std::vector< Vertex > Mesh;     // corners of quads

    void Add( Mesh & mesh, REAL x, REAL y, REAL z, REAL u, REAL v, Rgb const & c, float alpha = 1 )
    {
        mesh.push_back( Vertex{ float( x ), float( y ), float( z ), float( u ), float( v ), { Byte( c.r ), Byte( c.g ), Byte( c.b ), Byte( alpha ) } } );
    }

    // standing between two points
    void Upright( Mesh & mesh, eCoord const & p, eCoord const & q, REAL z0, REAL z1, Rgb const & c, float alpha = 1 )
    {
        Add( mesh, p.x, p.y, z0, 0, 0, c, alpha );
        Add( mesh, q.x, q.y, z0, 0, 0, c, alpha );
        Add( mesh, q.x, q.y, z1, 0, 0, c, alpha );
        Add( mesh, p.x, p.y, z1, 0, 0, c, alpha );
    }

    void Flat( Mesh & mesh, eCoord const & a, eCoord const & b, eCoord const & c, eCoord const & d, REAL z, Rgb const & color, float alpha = 1 )
    {
        for ( eCoord const & p: { a, b, c, d } )
        {
            Add( mesh, p.x, p.y, z, 0, 0, color, alpha );
        }
    }

    struct Point { REAL x, y, z; };
    Point At( eCoord const & p, REAL z ) { return Point{ p.x, p.y, z }; }

    void Quad( Mesh & mesh, Point const & a, Point const & b, Point const & c, Point const & d, Rgb const & low, Rgb const & high, float alpha = 1 )
    {
        Add( mesh, a.x, a.y, a.z, 0, 0, low, alpha );
        Add( mesh, b.x, b.y, b.z, 0, 0, low, alpha );
        Add( mesh, c.x, c.y, c.z, 0, 0, high, alpha );
        Add( mesh, d.x, d.y, d.z, 0, 0, high, alpha );
    }

    void Draw( Mesh const & mesh, bool textured )
    {
        if ( mesh.empty() )
        {
            return;
        }
        // four corners to two triangles
        static std::vector< GLushort > order;
        size_t const quads = std::min< size_t >( mesh.size() / 4, 16000 );
        for ( size_t i = order.size() / 6; i < quads; ++i )
        {
            for ( int corner: { 0, 1, 2, 0, 2, 3 } )
            {
                order.push_back( i * 4 + corner );
            }
        }
        glEnableClientState( GL_VERTEX_ARRAY );
        glEnableClientState( GL_COLOR_ARRAY );
        glVertexPointer( 3, GL_FLOAT, sizeof( Vertex ), &mesh[0].x );
        glColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( Vertex ), &mesh[0].color[0] );
        if ( textured )
        {
            glEnableClientState( GL_TEXTURE_COORD_ARRAY );
            glTexCoordPointer( 2, GL_FLOAT, sizeof( Vertex ), &mesh[0].u );
        }
        glDrawElements( GL_TRIANGLES, quads * 6, GL_UNSIGNED_SHORT, &order[0] );
        glDisableClientState( GL_VERTEX_ARRAY );
        glDisableClientState( GL_COLOR_ARRAY );
        glDisableClientState( GL_TEXTURE_COORD_ARRAY );
    }

    class City
    {
    public:
        bool on = false;
        std::vector< eCoord > blocks;

        City()
        {
            se_cityHook3D = &gCityLook::Render;
            se_cityZonesHook3D = &gCityLook::RenderPads;
        }

        void Build( gCityGen::Zone const * zone, REAL multiplier, REAL const rgb[3] )
        {
            on = zone != 0;
            blocks.clear();
            if ( !on )
            {
                return;
            }
            zone_ = *zone;
            scale_ = multiplier;
            cell_ = zone_.cell * scale_;
            Rgb const color = { float( rgb[0] ), float( rgb[1] ), float( rgb[2] ) };
            focus_ = se_focus3D;
            repaint_ = repaint_ || color.r != color_.r || color.g != color_.g || color.b != color_.b;
            color_ = color;
            heights_ = -1;

            int const n = zone_.size;
            for ( int y = 0; y < n; ++y )
            {
                for ( int x = 0, begin = -1; x <= n; ++x )
                {
                    bool const solid = High( x, y );
                    if ( solid && begin < 0 )
                    {
                        begin = x;
                    }
                    if ( !solid && begin >= 0 )
                    {
                        blocks.push_back( Corner( begin, y ) );
                        blocks.push_back( Corner( x, y + 1 ) );
                        begin = -1;
                    }
                }
            }
            Towers();
            Streets();
            Screens();
            Marks();
        }

        Rgb Color() const { return color_; }

        // ---- the pads: a sign on the floor, and the same one in light over it, to be seen from afar
        static Rgb PadColor( int kind )
        {
            static Rgb const colors[ gCityGen::PadCount ] = { { .25f, 1, 1 }, { 1, .92f, .3f }, { 1, .35f, .85f }, { .88f, .95f, 1 } };
            return colors[ kind ];
        }

        // the sign of a pad, about 2 wide and high: strokes between two points, thicker than lines
        static std::vector< std::pair< eCoord, eCoord > > const & Sign( int kind )
        {
            typedef eCoord C;
            static std::vector< std::pair< C, C > > const signs[ gCityGen::PadCount ] =
            {
                // two arrows ahead; one up, over a line; a flash; a shield
                { { C( -.8, -.9 ), C( .1, 0 ) }, { C( .1, 0 ), C( -.8, .9 ) }, { C( 0, -.9 ), C( .9, 0 ) }, { C( .9, 0 ), C( 0, .9 ) } },
                { { C( -.8, .2 ), C( 0, 1 ) }, { C( 0, 1 ), C( .8, .2 ) }, { C( 0, 1 ), C( 0, -.5 ) }, { C( -.7, -.9 ), C( .7, -.9 ) } },
                { { C( .3, 1 ), C( -.5, -.05 ) }, { C( -.5, -.05 ), C( .5, .05 ) }, { C( .5, .05 ), C( -.3, -1 ) } },
                { { C( -.8, .8 ), C( .8, .8 ) }, { C( .8, .8 ), C( .7, -.1 ) }, { C( .7, -.1 ), C( 0, -1 ) }, { C( 0, -1 ), C( -.7, -.1 ) }, { C( -.7, -.1 ), C( -.8, .8 ) } },
            };
            return signs[ kind ];
        }

        // draws a sign with the middle at m and the axes right and up
        static void AddSign( Mesh & mesh, int kind, Point const & m, Point const & right, Point const & up, REAL wide, Rgb const & c, float alpha )
        {
            auto on = [&]( eCoord const & p )
            {
                return Point{ m.x + right.x * p.x + up.x * p.y, m.y + right.y * p.x + up.y * p.y, m.z + right.z * p.x + up.z * p.y };
            };
            for ( auto const & stroke: Sign( kind ) )
            {
                eCoord along = stroke.second - stroke.first;
                along.Normalize();
                eCoord const side = along.Turn( 0, 1 ) * wide, more = along * wide;
                Quad( mesh, on( stroke.first - side - more ), on( stroke.second - side + more ), on( stroke.second + side + more ), on( stroke.first + side - more ), c, c, alpha );
            }
        }

        void Pads( eCamera const * cam )
        {
            RenderEnd( true );
            Mesh mesh;
            REAL const t = se_GameTime();
            eCoord const eye = cam ? cam->CameraPos() : eCoord( 0, 0 );
            for ( gCityGen::Pad const & pad: zone_.pads )
            {
                eCoord const m = eCoord( pad.x, pad.y ) * scale_, d = eCoord( pad.dx, pad.dy ), side = d.Turn( 0, 1 );
                REAL const away = ( m - eye ).Norm();
                if ( away > 160 )
                {
                    continue;
                }
                REAL const z = pad.floor * gCityGen::FloorHeight + REAL( .06 ), length = pad.Length() * cell_ / 2, width = pad.Width() * cell_ / 2;
                Rgb const c = PadColor( pad.kind );
                float const pulse = .5f + .5f * sin( t * 4 );
                eCoord const a = d * length, b = side * width;

                // the plate and its edge
                Flat( mesh, m - a - b, m + a - b, m + a + b, m - a + b, z, c, .13f + .06f * pulse );
                REAL const e = REAL( .22 );
                for ( int s = -1; s <= 1; s += 2 )
                {
                    eCoord const la = a * s, lb = b * s;
                    Flat( mesh, la + m - b, la + m + b, la + m + b - d * ( e * s ), la + m - b - d * ( e * s ), z + REAL( .01 ), c, .95f );
                    Flat( mesh, lb + m - a, lb + m + a, lb + m + a - side * ( e * s ), lb + m - a - side * ( e * s ), z + REAL( .01 ), c, .95f );
                }
                if ( pad.kind == gCityGen::Turbo || pad.kind == gCityGen::Jump )
                {
                    // arrows that run
                    REAL const step = pad.kind == gCityGen::Turbo ? 3 : REAL( 1.7 ), h = width * REAL( .6 ), thick = REAL( .55 );
                    REAL const shift = fmod( t * ( pad.kind == gCityGen::Turbo ? 12 : 4 ), step );
                    for ( REAL s = -length + shift; s + h * REAL( .6 ) + thick < length; s += step )
                    {
                        eCoord const tip = m + d * ( s + h * REAL( .6 ) ), more = d * thick;
                        float const alpha = .35f + .55f * float( ( s + length ) / ( 2 * length ) );
                        for ( int i = -1; i <= 1; i += 2 )
                        {
                            eCoord const end = m + d * s + side * ( h * i );
                            Flat( mesh, end, tip, tip + more, end + more, z + REAL( .02 ), c, alpha );
                        }
                    }
                }
                else
                {
                    REAL const size = std::min( length, width ) * REAL( .7 );
                    AddSign( mesh, pad.kind, At( m, z + REAL( .02 ) ), Point{ -side.x * size, -side.y * size, 0 }, Point{ d.x * size, d.y * size, 0 }, REAL( .1 ), c, .9f );
                }

                // light that rises from the edge
                REAL const high = REAL( 1.6 ) + REAL( .3 ) * pulse;
                eCoord const corner[4] = { m - a - b, m + a - b, m + a + b, m - a + b };
                for ( int i = 0; i < 4; ++i )
                {
                    eCoord const p = corner[i], q = corner[ ( i + 1 ) % 4 ];
                    Add( mesh, p.x, p.y, z, 0, 0, c, .3f );
                    Add( mesh, q.x, q.y, z, 0, 0, c, .3f );
                    Add( mesh, q.x, q.y, z + high, 0, 0, c, 0 );
                    Add( mesh, p.x, p.y, z + high, 0, 0, c, 0 );
                }

                // the sign over it, bigger from afar. It turns to who looks; who is over it needs none
                float const near = std::min( REAL( 1 ), std::max( REAL( 0 ), ( away - 6 ) / 8 ) );
                if ( near > 0 )
                {
                    eCoord look = m - eye;
                    look.Normalize();
                    REAL const size = REAL( 1.05 ) + std::min( away, REAL( 90 ) ) * REAL( .012 );
                    eCoord right = look.Turn( 0, -1 ) * size;
                    if ( pad.kind == gCityGen::Turbo && eCoord::F( right, d ) < 0 )
                    {
                        right = right * -1; // it points where the turbo goes
                    }
                    Point const middle = At( m, z + REAL( 2.6 ) + size + REAL( .25 ) * sin( t * 2 + pad.x ) );
                    // (dark behind it, so it stands out from the windows)
                    AddSign( mesh, pad.kind, middle, Point{ right.x, right.y, 0 }, Point{ 0, 0, size }, REAL( .24 ), c * .1f, .55f * near );
                    AddSign( mesh, pad.kind, middle, Point{ right.x, right.y, 0 }, Point{ 0, 0, size }, REAL( .13 ), c, .95f * near );
                }

                if ( pad.kind == gCityGen::Jump )
                {
                    // where one lands
                    eCoord const land = m + d * ( pad.distance * scale_ );
                    REAL const r = width * REAL( .5 ), lz = pad.target * gCityGen::FloorHeight + REAL( .07 );
                    for ( int i = 0; i < 16; ++i )
                    {
                        eCoord const p = eCoord( cos( i * M_PI / 8 ), sin( i * M_PI / 8 ) ), q = eCoord( cos( ( i + 1 ) * M_PI / 8 ), sin( ( i + 1 ) * M_PI / 8 ) );
                        Flat( mesh, land + p * r, land + q * r, land + q * ( r * REAL( .85 ) ), land + p * ( r * REAL( .85 ) ), lz, c, .75f );
                    }
                }
            }

            // rivals: a red ring on the floor grows with their nerves; a beam shows whom they stare at
            for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
            {
                gCycle const * cycle = dynamic_cast< gCycle const * >( se_PlayerNetIDs( i )->Object() );
                if ( !cycle || !cycle->Alive() || cycle->Airborne3D() || ( cycle->Nerve3D() < .25 && cycle->Stare3D() < .3 ) )
                {
                    continue;
                }
                eCoord const at = cycle->PredictPosition();
                REAL const z = cycle->Base3D() + REAL( .06 ), nerve = cycle->Nerve3D();
                if ( nerve >= .25 )
                {
                    REAL const r = REAL( 1.8 ) + nerve * ( 1 + REAL( .15 ) * sin( t * 14 ) ), in = r - REAL( .12 ) - REAL( .3 ) * nerve;
                    Rgb const red = { 1, .22f, .16f };
                    for ( int j = 0; j < 20; ++j )
                    {
                        eCoord const p( cos( j * M_PI / 10 ), sin( j * M_PI / 10 ) ), q( cos( ( j + 1 ) * M_PI / 10 ), sin( ( j + 1 ) * M_PI / 10 ) );
                        Flat( mesh, at + p * r, at + q * r, at + q * in, at + p * in, z, red, float( .25 + .6 * nerve ) );
                    }
                }
                gCycle const * seen = cycle->StaresAt3D();
                if ( cycle->Stare3D() >= .3 && seen && seen->Alive() )
                {
                    eCoord way = seen->PredictPosition() - at;
                    REAL const away = way.Norm();
                    if ( away > 4 )
                    {
                        way = way * ( 1 / away );
                        eCoord const side = way.Turn( 0, 1 );
                        REAL const end = std::min( away - 2, REAL( 9 ) );
                        Rgb const light = { 1, .85f, .45f };
                        Flat( mesh, at + way * REAL( 1.5 ) + side * REAL( .1 ), at + way * end + side * REAL( .9 ), at + way * end - side * REAL( .9 ), at + way * REAL( 1.5 ) - side * REAL( .1 ), z, light, float( .4 * cycle->Stare3D() ) );
                    }
                }
            }

            // cycles with a shield: a cage of light around them
            for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
            {
                gCycle const * cycle = dynamic_cast< gCycle const * >( se_PlayerNetIDs( i )->Object() );
                if ( !cycle || !cycle->Alive() || !cycle->Shielded3D() )
                {
                    continue;
                }
                eCoord const at = cycle->PredictPosition(), d = cycle->Direction();
                REAL const z = cycle->Base3D();
                Rgb const c = PadColor( gCityGen::Shield );
                int const n = 12;
                for ( int j = 0; j < n; ++j )
                {
                    auto on = [&]( int k, REAL level )
                    {
                        REAL const angle = k * 2 * M_PI / n + t * REAL( .8 ), r = cos( level * REAL( 1.2 ) );
                        eCoord const p = at + d * ( cos( angle ) * REAL( 1.9 ) * r ) + d.Turn( 0, 1 ) * ( sin( angle ) * REAL( 1.1 ) * r );
                        return At( p, z + REAL( .08 ) + REAL( 1.7 ) * sin( level * REAL( 1.2 ) ) );
                    };
                    Quad( mesh, on( j, 0 ), on( j + 1, 0 ), on( j + 1, REAL( .08 ) ), on( j, REAL( .08 ) ), c, c, .85f );
                    if ( ( j + int( t * 6 ) ) % 3 )
                    {
                        Quad( mesh, on( j, REAL( .12 ) ), on( j + 1, REAL( .12 ) ), on( j + 1, REAL( .55 ) ), on( j, REAL( .55 ) ), c, c, .1f + .06f * float( j % 2 ) );
                        Quad( mesh, on( j, REAL( .58 ) ), on( j + 1, REAL( .58 ) ), on( j + 1, 1 ), on( j, 1 ), c, c, .09f );
                    }
                }
            }

            if ( focus_ )
            {
                TrailLight( mesh, cam );
            }

            glPushAttrib( GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT );
            glDisable( GL_TEXTURE_2D );
            glDisable( GL_LIGHTING );
            glDisable( GL_CULL_FACE );
            glEnable( GL_DEPTH_TEST );
            glEnable( GL_BLEND );
            glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
            glDepthMask( GL_FALSE );
            Draw( mesh, false );
            glPopAttrib();
        }

        // the calm view: trails light the ground next to them
        void TrailLight( Mesh & mesh, eCamera const * cam ) const
        {
            REAL const step = 5, wide = REAL( 1.7 ), reach = 60;
            for ( tList< gNetPlayerWall > const * list: { &sg_netPlayerWalls, &sg_netPlayerWallsGridded } )
            {
                for ( int i = list->Len() - 1; i >= 0; --i )
                {
                    gNetPlayerWall const * wall = ( *list )( i );
                    gCycle const * cycle = wall->Cycle();
                    if ( !cycle || !cycle->Alive() )
                    {
                        continue;
                    }
                    eCoord const p = wall->EndPoint( 0 ), d = wall->EndPoint( 1 ) - p;
                    REAL const length = d.Norm();
                    if ( length < REAL( .05 ) )
                    {
                        continue;
                    }
                    int const parts = 1 + int( length / step );
                    eCoord const side = d.Turn( 0, 1 ) * ( wide / length );
                    Rgb const c = { float( cycle->color_.r_ ), float( cycle->color_.g_ ), float( cycle->color_.b_ ) };
                    // (it begins softly behind the cycle)
                    auto light = [&]( eCoord const & at ) { return .42f * float( std::min( REAL( 1 ), ( at - cycle->Position() ).Norm() / 7 ) ); };
                    for ( int k = 0; k < parts; ++k )
                    {
                        REAL const from = k / REAL( parts ), to = ( k + 1 ) / REAL( parts );
                        eCoord const a = p + d * from, b = p + d * to;
                        if ( cam && ( cam->CameraPos() - a ).Norm() > reach )
                        {
                            continue;
                        }
                        REAL const za = wall->BaseZ( from ) + REAL( .04 ), zb = wall->BaseZ( to ) + REAL( .04 );
                        float const la = light( a ), lb = light( b );
                        for ( int s = -1; s <= 1; s += 2 )
                        {
                            Add( mesh, a.x, a.y, za, 0, 0, c, la );
                            Add( mesh, b.x, b.y, zb, 0, 0, c, lb );
                            Add( mesh, b.x + side.x * s, b.y + side.y * s, zb, 0, 0, c, 0 );
                            Add( mesh, a.x + side.x * s, a.y + side.y * s, za, 0, 0, c, 0 );
                        }
                    }
                }
            }
        }

        void PadMarks( std::vector< std::pair< eCoord, int > > & marks ) const
        {
            for ( gCityGen::Pad const & pad: zone_.pads )
            {
                marks.push_back( std::make_pair( eCoord( pad.x, pad.y ) * scale_, int( pad.kind ) ) );
            }
        }

        void Render( eCamera const * cam )
        {
            RenderEnd( true );
            double const now = tSysTimeFloat();
            if ( focus_ != se_focus3D )
            {
                focus_ = se_focus3D;
                repaint_ = true;
                heights_ = -1;
                Streets();
            }
            Paint();
            if ( !focus_ )
            {
                Blink( now );
            }
            Walls();

            glDisable( GL_LIGHTING );
            glDisable( GL_CULL_FACE );
            glDisable( GL_BLEND );
            glEnable( GL_DEPTH_TEST );
            glDepthMask( GL_TRUE );
            TexMatrix();
            IdentityMatrix();
            ModelMatrix();

            for ( int i = 0; i < s_styles; ++i )
            {
                facades_[i]->Select();
                if ( facades_[i]->Loaded() )
                {
                    Draw( fronts_[i], true );
                }
                else
                {
                    // textures are switched off
                    glDisable( GL_TEXTURE_2D );
                    Draw( bare_[i], false );
                }
            }
            glDisable( GL_TEXTURE_2D );
            Draw( solid_, false );
            Draw( signs_, false );
            if ( !focus_ )
            {
                Draw( frames_, false );
            }

            glEnable( GL_BLEND );
            glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
            glDepthMask( GL_FALSE );
            Draw( ground_, false );
            Draw( scars_, false );
            if ( sg_lights )
            {
                glBlendFunc( GL_SRC_ALPHA, GL_ONE );
                Glow( cam );
                glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
            }
            glDepthMask( GL_TRUE );
            glDisable( GL_BLEND );
            if ( !focus_ )
            {
                News( now );
            }
            Wrecks( cam );
            glEnable( GL_TEXTURE_2D );
            glEnable( GL_BLEND );
            glColor4f( 1, 1, 1, 1 );
        }

    private:
        bool Solid( int x, int y ) const
        {
            return x >= 0 && y >= 0 && x < zone_.size && y < zone_.size && zone_.At( x, y ).kind != gCityGen::Street;
        }

        bool High( int x, int y ) const { return Inside( x, y ) && zone_.At( x, y ).kind == gCityGen::Tower; }

        // ground to drive on, not under or on anything
        bool Clear( int x, int y ) const
        {
            if ( x < 0 || y < 0 || x >= zone_.size || y >= zone_.size )
            {
                return false;
            }
            gCityGen::Cell const & c = zone_.At( x, y );
            return c.kind == gCityGen::Street && !c.decks;
        }

        bool Inside( int x, int y ) const { return x >= 0 && y >= 0 && x < zone_.size && y < zone_.size; }
        bool Way( int x, int y ) const { return Inside( x, y ) && !Solid( x, y ); }
        eCoord Corner( REAL x, REAL y ) const { return eCoord( x * cell_, y * cell_ ); }

        // ---- the windows
        struct Window { bool on; int look; };
        struct Blinking { double at; int style, window; bool on; };

        Rgb Neon() const { return color_ * .82f + Rgb{ .16f, .17f, .18f }; }

        // cold lights, those of the owner, and here and there a warm one
        Rgb Shine( int look ) const
        {
            Rgb const own = color_ * .62f + Rgb{ .34f, .36f, .38f };
            Rgb const lights[6] = { { .74f, .93f, 1 }, own, { .9f, .97f, 1 }, own, { .74f, .93f, 1 }, { 1, .82f, .52f } };
            return lights[ look % 6 ];
        }

        // one window and the wall around it. all: only where light can come from, for the glow
        void PaintWindow( Picture & picture, int style, int bay, int floor, bool lit, int look, bool all )
        {
            int const x = bay * s_tile, y = floor * s_tile;
            Rgb const black = { 0, 0, 0 };
            Rgb const wall = all ? black : color_ * .035f + Rgb{ .014f, .018f, .026f };
            Rgb const panel = all ? black : color_ * .055f + Rgb{ .024f, .03f, .042f };
            Rgb const seam = all ? black : color_ * .16f + Rgb{ .02f, .025f, .035f };
            Rgb const glass = all ? black : color_ * .07f + Rgb{ .02f, .03f, .05f };
            Rgb const neon = all ? Rgb{ .4f, .4f, .4f } : focus_ ? Neon() * .22f : Neon();
            Rgb const shine = all ? Rgb{ 1, 1, 1 } : focus_ ? Rgb{ .2f, .225f, .26f } : Shine( look );
            auto box = [&]( int x0, int y0, int x1, int y1, Rgb const & c ) { picture.Box( x + x0, y + y0, x + x1, y + y1, c ); };

            // plates with a gap around them
            box( 0, 0, s_tile, s_tile, wall );
            box( 1, 1, s_tile - 1, s_tile - 1, panel );

            auto slit = [&]( int x0, int y0, int x1, int y1 )
            {
                box( x0 - 1, y0 - 1, x1 + 1, y1 + 1, seam );
                for ( int dy = y0; dy < y1; ++dy )
                {
                    float const up = float( dy - y0 + 1 ) / ( y1 - y0 );
                    box( x0, dy, x1, dy + 1, lit ? shine * ( .66f + .34f * up ) : glass * ( .7f + up ) );
                }
                if ( lit && look % 7 == 3 && y1 - y0 > 6 )
                {
                    // somebody looks out
                    int const m = x0 + 2 + look % std::max( 1, x1 - x0 - 5 );
                    box( m, y0, m + 3, y0 + 4, shine * .12f );
                    box( m + 1, y0 + 4, m + 2, y0 + 6, shine * .12f );
                }
            };

            if ( floor == 0 )
            {
                if ( bay % 4 == 1 )
                {
                    // the entrance: a gate of light, narrower at the top
                    for ( int dy = 0; dy < 25; ++dy )
                    {
                        int const in = 5 + dy / 5;
                        box( in, dy, s_tile - in, dy + 1, neon );
                        if ( dy < 22 )
                        {
                            box( in + 2, dy, s_tile - in - 2, dy + 1, black );
                            box( in + 3, dy, s_tile - in - 3, dy + 1, shine * ( .95f - .026f * dy ) );
                        }
                    }
                    // two doors
                    box( 15, 0, 17, 22, all ? black : wall );
                    box( 13, 8, 14, 12, black );
                    box( 18, 8, 19, 12, black );
                    // the way in
                    box( 0, 27, s_tile, 28, neon * .7f );
                }
                else if ( bay % 4 == 3 )
                {
                    // lines like on a circuit board
                    box( 0, 27, 13, 28, neon * .7f );
                    for ( int i = 0; i < 6; ++i )
                    {
                        box( 12 + i, 27 - i, 14 + i, 28 - i, neon * .7f );
                    }
                    box( 17, 6, 18, 23, neon * .7f );
                    box( 15, 3, 20, 7, neon );
                    box( 17, 4, 18, 6, black );
                    box( 24, 27, s_tile, 28, neon * .7f );
                    box( 23, 12, 24, 28, neon * .5f );
                    box( 22, 9, 26, 13, neon * .8f );
                }
                else
                {
                    slit( 4, 12, 28, 20 );
                    box( 0, 27, s_tile, 28, neon * .7f );
                    box( 4, 5, 28, 6, seam );
                }
                return;
            }

            switch ( style )
            {
            case 0:     // low blocks
                slit( 3, 13, 29, 19 );
                box( 0, 27, s_tile, 28, neon * .7f );
                break;
            case 1:     // bands of light around the tower
                if ( floor % 4 == 3 )
                {
                    box( 0, 13, s_tile, 15, neon );
                    box( 0, 18, s_tile, 19, neon * .5f );
                }
                else
                {
                    slit( 0, 11, s_tile, 20 );
                    box( 0, 10, 1, 21, wall );
                }
                break;
            default:    // ribs from the bottom to the top
                if ( bay % 4 == 0 )
                {
                    box( 13, 0, 15, s_tile, neon );
                    box( 17, 0, 19, s_tile, neon );
                }
                else
                {
                    slit( 6, 3, 13, 29 );
                    box( 15, 0, 17, s_tile, seam );
                    if ( ( look + floor ) % 3 )
                    {
                        slit( 19, 3, 26, 29 );
                    }
                }
                break;
            }
        }

        void Paint()
        {
            if ( !facades_[0] )
            {
                gSeedRandom random( 4711 );
                for ( int i = 0; i < s_styles; ++i )
                {
                    facades_[i] = tNEW( Picture )( s_bays * s_tile, s_floors * s_tile );
                    masks_[i] = tNEW( Picture )( s_bays * s_tile, s_floors * s_tile );
                    for ( int w = 0; w < s_bays * s_floors; ++w )
                    {
                        windows_[i][w] = Window{ random.Chance( w < s_bays ? 75 : 42 ), random.Range( 0, 1000 ) };
                        PaintWindow( *masks_[i], i, w % s_bays, w / s_bays, true, 1, true );
                    }
                    masks_[i]->AllChanged();
                }
                news_ = tNEW( Picture )( 256, 512 );
            }
            if ( repaint_ )
            {
                repaint_ = false;
                for ( int i = 0; i < s_styles; ++i )
                {
                    for ( int w = 0; w < s_bays * s_floors; ++w )
                    {
                        bool on = windows_[i][w].on;
                        int const floor = w / s_bays, half = w % s_bays / 4;
                        if ( focus_ && floor )
                        {
                            // few lights, in groups
                            on = ( floor * 7 + half * 5 + i * 3 ) % 11 < 3;
                        }
                        PaintWindow( *facades_[i], i, w % s_bays, w / s_bays, on, windows_[i][w].look, false );
                    }
                    facades_[i]->AllChanged();
                }
            }
            if ( write_ )
            {
                write_ = false;
                WriteNews();
            }
        }

        void Switch( int style, int window, bool on )
        {
            windows_[ style ][ window ].on = on;
            int const bay = window % s_bays, floor = window / s_bays;
            PaintWindow( *facades_[ style ], style, bay, floor, on, windows_[ style ][ window ].look, false );
            facades_[ style ]->Changed( bay * s_tile, floor * s_tile, s_tile, s_tile );
        }

        // somebody comes home, somebody goes to bed
        void Blink( double now )
        {
            if ( !sg_lights )
            {
                return;
            }
            if ( now > nextBlink_ )
            {
                nextBlink_ = now + .15 + .1 * chance_.Range( 0, 5 );
                int const style = chance_.Range( 0, s_styles - 1 ), window = chance_.Range( 0, s_bays * s_floors - 1 );
                // (entrances stay lit)
                if ( window >= s_bays || window % 4 % 2 == 0 )
                {
                    Window & w = windows_[ style ][ window ];
                    bool const on = !w.on;
                    if ( on )
                    {
                        w.look = chance_.Range( 0, 1000 );
                        // some lamps take a moment
                        if ( chance_.Chance( 30 ) )
                        {
                            blinking_.push_back( Blinking{ now + .07, style, window, false } );
                            blinking_.push_back( Blinking{ now + .2, style, window, true } );
                        }
                    }
                    Switch( style, window, on );
                }
            }
            for ( size_t i = 0; i < blinking_.size(); )
            {
                if ( blinking_[i].at > now )
                {
                    ++i;
                    continue;
                }
                Blinking const b = blinking_[i];
                blinking_.erase( blinking_.begin() + i );
                Switch( b.style, b.window, b.on );
            }
        }

        // the calm view: nearly grey, and darker
        void Calm( Mesh & mesh, float light ) const
        {
            if ( !focus_ )
            {
                return;
            }
            for ( Vertex & v: mesh )
            {
                float const grey = v.color[0] * .3f + v.color[1] * .5f + v.color[2] * .2f;
                float const tint[3] = { .88f, .97f, 1.12f };
                for ( int i = 0; i < 3; ++i )
                {
                    v.color[i] = GLubyte( std::min( 255.f, ( v.color[i] * .1f + grey * tint[i] * .9f ) * light ) );
                }
            }
        }

        // ---- the buildings
        static int Style( gCityGen::Cell const & c ) { return c.kind == gCityGen::Tower ? 1 + c.lot / 2 % 2 : 0; }
        static REAL Shift( gCityGen::Cell const & c ) { return ( c.lot / 8 % s_bays ) / REAL( s_bays ); }

        struct Front { eCoord p, q, out; REAL u0, u1, z0, h; int style; Rgb shade; };

        // begin and end: where the wall is in the whole front, in meters; length: of that
        Front MakeFront( eCoord const & p, eCoord const & q, REAL begin, REAL end, REAL length, REAL z0, REAL h, int inside ) const
        {
            gCityGen::Cell const & c = zone_.cells[ inside ];
            int const n = zone_.size;
            Front f;
            f.p = p;
            f.q = q;
            eCoord const along = q - p, middle = Corner( inside % n + REAL( .5 ), inside / n + REAL( .5 ) );
            f.out = along.Turn( 0, 1 );
            f.out.Normalize();
            if ( eCoord::F( f.out, middle - p ) > 0 )
            {
                f.out = -f.out;
            }
            // (whole windows only)
            REAL const bays = std::max( REAL( 1 ), REAL( floor( length / s_floor + REAL( .5 ) ) ) );
            f.u0 = Shift( c ) + begin / length * bays / s_bays;
            f.u1 = Shift( c ) + end / length * bays / s_bays;
            f.z0 = z0;
            f.h = h;
            f.style = Style( c );
            f.shade = Rgb{ 1, 1, 1 } * ( fabs( f.out.x ) > .5 ? 1.f : .84f );
            return f;
        }

        // foot: what the wall stands on, at p and at q. A line of light follows it, up a ramp too
        void AddFront( Front const & f, REAL foot0, REAL foot1 )
        {
            REAL const v = 1 / ( s_floor * s_floors );
            Rgb const bare = color_ * .06f + Rgb{ .02f, .026f, .036f };
            Mesh & mesh = fronts_[ f.style ];
            Add( mesh, f.p.x, f.p.y, f.z0, f.u0, f.z0 * v, f.shade );
            Add( mesh, f.q.x, f.q.y, f.z0, f.u1, f.z0 * v, f.shade );
            Add( mesh, f.q.x, f.q.y, f.h, f.u1, f.h * v, f.shade );
            Add( mesh, f.p.x, f.p.y, f.h, f.u0, f.h * v, f.shade );
            Upright( bare_[ f.style ], f.p, f.q, f.z0, f.h, bare );
            // the edges at the top and at the bottom shine
            eCoord const out = f.out * REAL( .05 );
            Upright( solid_, f.p + out, f.q + out, f.h - REAL( .2 ), f.h, Neon() );
            Rgb const line = Neon() * .6f;
            Quad( solid_, At( f.p + out, foot0 ), At( f.q + out, foot1 ), At( f.q + out, foot1 + REAL( .12 ) ), At( f.p + out, foot0 + REAL( .12 ) ), line, line );
        }

        // the side of a ramp: a wedge with lines of light that climb with it, and a rail over it
        void AddRail( Front const & f, REAL top0, REAL top1 )
        {
            REAL const rail = gCityGen::RailHeight, length = ( f.q - f.p ).Norm();
            Rgb const dark = color_ * .05f + Rgb{ .018f, .023f, .032f }, neon = Neon();
            auto at = [&]( REAL place, REAL down ) { return ( top0 + ( top1 - top0 ) * place ) - down; };
            auto band = [&]( REAL down, REAL wide, Rgb const & c )
            {
                // (as far as it is over the ground)
                REAL from = 0, to = 1;
                REAL const z0 = at( 0, down + wide ) - f.z0, z1 = at( 1, down + wide ) - f.z0;
                if ( z0 <= 0 && z1 <= 0 )
                {
                    return;
                }
                if ( z0 < 0 )
                {
                    from = z0 / ( z0 - z1 );
                }
                if ( z1 < 0 )
                {
                    to = z0 / ( z0 - z1 );
                }
                eCoord const a = f.p + ( f.q - f.p ) * from, b = f.p + ( f.q - f.p ) * to;
                for ( int s = -1; s <= 1; s += 2 )
                {
                    eCoord const out = f.out * ( s * REAL( .05 ) );
                    Quad( solid_, At( a + out, at( from, down + wide ) ), At( b + out, at( to, down + wide ) ), At( b + out, at( to, down ) ), At( a + out, at( from, down ) ), c, c );
                }
            };
            Quad( solid_, At( f.p, f.z0 ), At( f.q, f.z0 ), At( f.q, std::max( f.z0, at( 1, rail ) ) ), At( f.p, std::max( f.z0, at( 0, rail ) ) ), dark * .8f, dark * 1.8f );
            band( rail - REAL( .1 ), REAL( .22 ), neon );
            for ( int i = 1; i <= 5; ++i )
            {
                band( rail + i, REAL( .07 ), neon * ( .5f - .07f * i ) );
            }
            band( 0, REAL( .1 ), neon );
            int const posts = std::max( 1, int( length / 2 ) );
            eCoord const wide = ( f.q - f.p ) * ( REAL( .05 ) / std::max( length, REAL( .1 ) ) );
            for ( int i = 0; i <= posts; ++i )
            {
                REAL const place = i / REAL( posts );
                eCoord const m = f.p + ( f.q - f.p ) * place;
                Upright( solid_, m - wide, m + wide, at( place, rail ), at( place, 0 ), neon * .55f );
            }
        }

        // ---- what is on top of the towers: narrower blocks, points, blades, rings
        struct Body { int x0, y0, x1, y1, height, lot; std::vector< int > cells; };
        struct Rect
        {
            REAL x0, y0, x1, y1;
            Rect In( REAL d ) const { return Rect{ x0 + d, y0 + d, x1 - d, y1 - d }; }
            eCoord At( int i ) const { return eCoord( i % 4 == 1 || i % 4 == 2 ? x1 : x0, i % 4 >= 2 ? y1 : y0 ); }
        };

        void Towers()
        {
            bodies_.clear();
            int const n = zone_.size;
            for ( int c = 0; c < n * n; ++c )
            {
                gCityGen::Cell const & cell = zone_.cells[c];
                if ( cell.kind != gCityGen::Tower )
                {
                    continue;
                }
                Body * body = 0;
                for ( Body & other: bodies_ )
                {
                    if ( other.lot == cell.lot )
                    {
                        body = &other;
                    }
                }
                if ( !body )
                {
                    bodies_.push_back( Body{ c % n, c / n, c % n, c / n, cell.height, cell.lot, {} } );
                    body = &bodies_.back();
                }
                body->x1 = std::max( body->x1, c % n );
                body->y1 = std::max( body->y1, c / n );
                body->cells.push_back( c );
            }
        }

        // four walls between two rectangles, with bright corners. style -1: no windows
        void Storey( Rect const & low, REAL z0, Rect const & high, REAL z1, int style, REAL shift )
        {
            Rgb const dark = color_ * .05f + Rgb{ .018f, .023f, .032f }, neon = Neon();
            REAL const v = 1 / ( s_floor * s_floors );
            for ( int i = 0; i < 4; ++i )
            {
                eCoord const a = low.At( i ), b = low.At( i + 1 ), c = high.At( i + 1 ), d = high.At( i );
                float const shade = i % 2 ? 1.f : .84f;
                if ( style >= 0 )
                {
                    REAL const u = std::max( REAL( 1 ), REAL( floor( ( b - a ).Norm() / s_floor + REAL( .5 ) ) ) ) / s_bays;
                    Rgb const white = Rgb{ 1, 1, 1 } * shade;
                    Mesh & mesh = fronts_[ style ];
                    Add( mesh, a.x, a.y, z0, shift, z0 * v, white );
                    Add( mesh, b.x, b.y, z0, shift + u, z0 * v, white );
                    Add( mesh, c.x, c.y, z1, shift + u, z1 * v, white );
                    Add( mesh, d.x, d.y, z1, shift, z1 * v, white );
                    Quad( bare_[ style ], At( a, z0 ), At( b, z0 ), At( c, z1 ), At( d, z1 ), dark, dark );
                }
                else
                {
                    Quad( solid_, At( a, z0 ), At( b, z0 ), At( c, z1 ), At( d, z1 ), dark * shade, dark * ( shade * 1.8f ) );
                }
                // along the corner and along the top
                eCoord side = b - a, up = c - d;
                side = side * ( REAL( .16 ) / std::max( REAL( .01 ), side.Norm() ) );
                eCoord const out = side.Turn( 0, REAL( -.3 ) );
                Quad( solid_, At( a + out, z0 ), At( a + side + out, z0 ), At( d + side + out, z1 ), At( d + out, z1 ), neon, neon );
                Quad( solid_, At( b - side + out, z0 ), At( b + out, z0 ), At( c + out, z1 ), At( c - side + out, z1 ), neon, neon );
                if ( up.Norm() > REAL( .4 ) )
                {
                    Quad( solid_, At( d + out, z1 - REAL( .2 ) ), At( c + out, z1 - REAL( .2 ) ), At( c + out, z1 ), At( d + out, z1 ), neon, neon );
                }
            }
        }

        void Lid( Rect const & r, REAL z )
        {
            Flat( solid_, r.At( 0 ), r.At( 1 ), r.At( 2 ), r.At( 3 ), z, color_ * .07f + Rgb{ .02f, .026f, .036f } );
        }

        // a light on a mast
        void Mast( Rect const & r, REAL z, REAL height )
        {
            eCoord const m = ( r.At( 0 ) + r.At( 2 ) ) * REAL( .5 );
            Upright( solid_, m - eCoord( .14, 0 ), m + eCoord( .14, 0 ), z, z + height, Neon() );
            Upright( solid_, m - eCoord( 0, .14 ), m + eCoord( 0, .14 ), z, z + height, Neon() );
        }

        void Crown( Body const & b )
        {
            Rect const full = { b.x0 * cell_, b.y0 * cell_, ( b.x1 + 1 ) * cell_, ( b.y1 + 1 ) * cell_ };
            REAL const h = b.height, shift = ( b.lot / 8 % s_bays ) / REAL( s_bays );
            int const style = 1 + b.lot / 2 % 2;
            bool const middle = b.lot == 1 << 22;
            switch ( middle ? 1 : b.lot / 4 % 4 )
            {
            case 0:
            {
                // steps
                Rect const one = full.In( 2 ), two = full.In( REAL( 4.5 ) );
                REAL const z = h + REAL( floor( h / 9 + 1 ) ) * 3;
                Storey( full, h, one, h + REAL( 1.5 ), -1, 0 );
                Storey( one, h + REAL( 1.5 ), one, z, style, shift );
                Storey( one, z, two, z + 1, -1, 0 );
                Storey( two, z + 1, two, z + 7, style, shift );
                Lid( two, z + 7 );
                Mast( two, z + 7, 7 );
                break;
            }
            case 1:
            {
                // a point, with rings of light
                REAL const high = middle ? 34 : 9 + h * REAL( .6 ), most = std::min( full.x1 - full.x0, full.y1 - full.y0 ) * REAL( .42 );
                Rect below = full;
                for ( int i = 1; i <= 4; ++i )
                {
                    Rect const above = full.In( most * i / 4 );
                    Storey( below, h + high * ( i - 1 ) / 4, above, h + high * i / 4, -1, 0 );
                    below = above;
                }
                Lid( below, h + high );
                Mast( below, h + high, middle ? 22 : 9 );
                break;
            }
            case 2:
            {
                // two blades
                bool const wide = full.x1 - full.x0 > full.y1 - full.y0;
                for ( int i = 0; i < 2; ++i )
                {
                    Rect r = full;
                    ( wide ? ( i ? r.x0 : r.x1 ) : ( i ? r.y0 : r.y1 ) ) = wide ? full.x0 + ( full.x1 - full.x0 ) * ( i ? REAL( .6 ) : REAL( .4 ) )
                                                                               : full.y0 + ( full.y1 - full.y0 ) * ( i ? REAL( .6 ) : REAL( .4 ) );
                    REAL const z = h + ( ( i + b.lot / 16 ) % 2 ? 15 : 9 );
                    Storey( r, h, r, z, style, shift );
                    Storey( r, z, r.In( REAL( 1.4 ) ), z + 3, -1, 0 );
                    Lid( r.In( REAL( 1.4 ) ), z + 3 );
                }
                Lid( full, h );
                break;
            }
            default:
                // plates that float over each other
                Lid( full, h );
                for ( int i = 0; i < 3; ++i )
                {
                    REAL const z = h + 1 + i * REAL( 3.2 );
                    Rect const plate = full.In( REAL( .4 ) + i * REAL( 1.5 ) ), neck = full.In( 3 + i );
                    Storey( neck, z - 1, neck, z + REAL( .8 ), -1, 0 );
                    Lid( plate, z + REAL( .8 ) );
                    Storey( plate, z + REAL( .8 ), plate, z + REAL( 2.2 ), -1, 0 );
                    Lid( plate, z + REAL( 2.2 ) );
                }
                break;
            }
        }

        // the walls as high as they are now: they grow at the beginning, and get out of the way
        // of the camera
        void Walls()
        {
            REAL heights = 1;
            int count = 0;
            for ( int i = se_rimWalls.Len() - 1; i >= 0; --i )
            {
                gWallRim const * wall = dynamic_cast< gWallRim const * >( se_rimWalls[i] );
                if ( wall && wall->CityCell() >= 0 && wall->Edge() )
                {
                    ++count;
                    heights += wall->RenderHeight() * ( 1 + i % 7 );
                }
            }
            if ( heights == heights_ && count == count_ )
            {
                return;
            }
            heights_ = heights;
            count_ = count;

            walls_.clear();
            solid_.clear();
            for ( int i = 0; i < s_styles; ++i )
            {
                fronts_[i].clear();
                bare_[i].clear();
            }
            int const n = zone_.size;
            std::vector< char > low( n * n, 0 );
            for ( int i = se_rimWalls.Len() - 1; i >= 0; --i )
            {
                gWallRim const * wall = dynamic_cast< gWallRim const * >( se_rimWalls[i] );
                if ( !wall || wall->CityCell() < 0 || !wall->Edge() )
                {
                    continue;
                }
                int const inside = wall->CityCell();
                REAL const h = wall->RenderHeight();
                if ( h < zone_.cells[ inside ].height - REAL( .01 ) )
                {
                    low[ inside ] = 1;
                }
                if ( wall->Rail3D() )
                {
                    REAL const top0 = wall->Top3D( 0 ), top1 = wall->Top3D( 1 );
                    if ( h > std::max( top0, top1 ) - REAL( .3 ) )
                    {
                        AddRail( MakeFront( wall->EndPoint( 0 ), wall->EndPoint( 1 ), 0, 1, 1, wall->Low3D(), h, inside ), top0, top1 );
                    }
                }
                else if ( h > wall->Low3D() + REAL( .05 ) )
                {
                    walls_.push_back( MakeFront( wall->EndPoint( 0 ), wall->EndPoint( 1 ), wall->Begin(), wall->End(), wall->CityLength(), wall->Low3D(), h, inside ) );
                    AddFront( walls_.back(), wall->Foot3D( 0 ), wall->Foot3D( 1 ) );
                }
            }

            // the towers over their walls. Not where a wall is down: what is behind it would hang
            // in the air
            for ( Body const & body: bodies_ )
            {
                bool down = false;
                for ( int c: body.cells )
                {
                    down = down || low[c];
                }
                for ( int c: body.cells )
                {
                    low[c] = down;
                }
                if ( !down )
                {
                    Crown( body );
                }
            }
            for ( int c = 0; c < n * n; ++c )
            {
                gCityGen::Cell const & cell = zone_.cells[c];
                if ( cell.kind != gCityGen::Tower || low[c] )
                {
                    continue;
                }
                // over the tower next door
                int const x = c % n, y = c / n;
                eCoord const ends[4][2] =
                {
                    { Corner( x + 1, y ), Corner( x + 1, y + 1 ) }, { Corner( x, y + 1 ), Corner( x + 1, y + 1 ) },
                    { Corner( x, y ), Corner( x, y + 1 ) }, { Corner( x, y ), Corner( x + 1, y ) },
                };
                int const next[4] = { c + 1, c + n, c - 1, c - n };
                for ( int i = 0; i < 4; ++i )
                {
                    gCityGen::Cell const & other = zone_.cells[ next[i] ];
                    if ( other.kind == gCityGen::Tower && other.lot != cell.lot && ( other.height < cell.height || low[ next[i] ] ) )
                    {
                        REAL const foot = low[ next[i] ] ? 0 : other.height;
                        AddFront( MakeFront( ends[i][0], ends[i][1], 0, cell_, cell_, foot, cell.height, c ), foot, foot );
                    }
                }
            }
            Calm( solid_, .42f );
        }

        // ---- the floor: light along the walls, lines in the middle of the streets, and arrows
        // up the ramps
        void Streets()
        {
            ground_.clear();
            signs_.clear();
            int const n = zone_.size;
            Rgb const neon = Neon(), white = color_ * .3f + Rgb{ .6f, .64f, .68f };
            REAL const z = REAL( .03 );
            for ( gCityGen::Wall const & w: zone_.walls )
            {
                eCoord const p = eCoord( w.x0, w.y0 ) * scale_, q = eCoord( w.x1, w.y1 ) * scale_;
                Front const f = MakeFront( p, q, 0, 1, 1, w.low, w.height, w.inside );
                // (not on ramps)
                eCoord const next = ( p + q ) * REAL( .5 ) + f.out * REAL( .5 );
                int const x = int( floor( next.x / cell_ ) ), y = int( floor( next.y / cell_ ) );
                if ( Inside( x, y ) && zone_.At( x, y ).kind == gCityGen::Ramp )
                {
                    continue;
                }
                eCoord const near = f.out * REAL( .1 ), far = f.out * REAL( 1.5 ), line = f.out * REAL( .8 ), edge = f.out * REAL( .92 );
                for ( auto const & v: { std::make_pair( p + near, .34f ), std::make_pair( q + near, .34f ), std::make_pair( q + far, 0.f ), std::make_pair( p + far, 0.f ) } )
                {
                    Add( ground_, v.first.x, v.first.y, w.low + z, 0, 0, neon, v.second );
                }
                if ( w.low )
                {
                    // (roofs are drawn later, over everything that leaves no depth)
                    Flat( signs_, p + line, q + line, q + edge, p + edge, w.low + z * 2, neon * .5f );
                }
                else
                {
                    Flat( ground_, p + line, q + line, q + edge, p + edge, w.low + z, neon, .55f );
                }
            }

            gSeedRandom random( 77 );
            for ( int y = 0; y < n; ++y )
            {
                for ( int x = 0; x < n; ++x )
                {
                    gCityGen::Cell const & cell = zone_.At( x, y );
                    eCoord const middle = Corner( x + REAL( .5 ), y + REAL( .5 ) );
                    if ( cell.kind == gCityGen::Ramp )
                    {
                        static int const dx[4] = { 0, 1, 0, -1 }, dy[4] = { 1, 0, -1, 0 };
                        eCoord const up = eCoord( dx[ cell.side ], dy[ cell.side ] ), side = up.Turn( 0, 1 );
                        auto on = [&]( REAL along, REAL aside )
                        {
                            REAL const height = cell.height - s_floor * ( REAL( .5 ) - along / cell_ ) + REAL( .07 );
                            return At( middle + up * along + side * aside, height );
                        };
                        for ( int i = -1; i <= 1; ++i )
                        {
                            REAL const at = i * cell_ * REAL( .28 ), wide = cell_ * REAL( .2 );
                            float const alpha = .5f + .18f * i;
                            for ( int s = -1; s <= 1; s += 2 )
                            {
                                Quad( signs_, on( at + REAL( 1.2 ), 0 ), on( at - REAL( .9 ), s * wide ), on( at - REAL( .2 ), s * wide ), on( at + REAL( 1.9 ), 0 ), white * alpha, white * alpha );
                            }
                        }
                        continue;
                    }
                    if ( cell.kind != gCityGen::Street )
                    {
                        continue;
                    }
                    // half a line to every side where the street goes on
                    bool const open[4] = { Way( x, y + 1 ), Way( x + 1, y ), Way( x, y - 1 ), Way( x - 1, y ) };
                    int const count = open[0] + open[1] + open[2] + open[3];
                    bool const straight = count == 2 && open[0] == open[2];
                    REAL const from = straight ? 0 : REAL( 1.7 );
                    for ( int d = 0; d < 4; ++d )
                    {
                        if ( !open[d] )
                        {
                            continue;
                        }
                        eCoord const along = d == 0 ? eCoord( 0, 1 ) : d == 1 ? eCoord( 1, 0 ) : d == 2 ? eCoord( 0, -1 ) : eCoord( -1, 0 );
                        eCoord const across = along.Turn( 0, 1 );
                        for ( int s = -1; s <= 1; s += 2 )
                        {
                            eCoord const a = middle + along * from + across * ( s * REAL( .3 ) ), b = middle + along * ( cell_ / 2 ) + across * ( s * REAL( .3 ) ), w = across * REAL( .06 );
                            Flat( ground_, a - w, b - w, b + w, a + w, z, white, .5f );
                        }
                        // a line that leaves for the wall, like on a circuit board
                        if ( straight && random.Chance( 70 ) )
                        {
                            REAL const at = random.Range( 5, 40 ) * cell_ / 100, aside = random.Chance( 50 ) ? 1 : -1, far = cell_ * REAL( .3 );
                            eCoord const s = across * aside, w = along * REAL( .07 );
                            eCoord const a = middle + along * at + s * REAL( .4 ), b = a + s * REAL( 1.6 ) + along * REAL( 1.6 ), c = middle + along * ( at + REAL( 1.6 ) ) + s * far;
                            Flat( ground_, a - w, b - w, b + w, a + w, z, neon, .4f );
                            Flat( ground_, b - w, c - w, c + w, b + w, z, neon, .4f );
                            eCoord const l = along * REAL( .35 ), m = s * REAL( .35 );
                            Flat( ground_, c - l, c + m, c + l, c - m, z, neon, .7f );
                        }
                    }
                    if ( !straight )
                    {
                        // where streets meet: a diamond
                        for ( int d = 0; d < 4; ++d )
                        {
                            eCoord const a = d == 0 ? eCoord( 0, 1 ) : d == 1 ? eCoord( 1, 0 ) : d == 2 ? eCoord( 0, -1 ) : eCoord( -1, 0 ), b = a.Turn( 0, 1 );
                            Flat( ground_, middle + a * REAL( 1.7 ), middle + b * REAL( 1.7 ), middle + b * REAL( 1.5 ), middle + a * REAL( 1.5 ), z, white, .6f );
                        }
                    }
                }
            }
            Calm( signs_, .3f );
            Calm( ground_, .5f );
        }

        // ---- the screens
        struct Screen { eCoord left, right; REAL z, height; };

        void AddScreen( eCoord const & left, eCoord const & right, REAL z )
        {
            REAL const width = ( right - left ).Norm(), height = width * 40 / 128;
            screens_.push_back( Screen{ left, right, z, height } );
            // the case around it
            eCoord const along = ( right - left ) * ( 1 / width );
            eCoord const back = along.Turn( 0, 1 );     // away from who looks at it
            REAL const rim = REAL( .25 );
            eCoord const l = left - along * rim, r = right + along * rim, deep = back * REAL( .5 ), step = back * REAL( .03 );
            Rgb const steel = color_ * .12f + Rgb{ .05f, .055f, .065f };
            Upright( frames_, l + step, r + step, z - rim, z + height + rim, steel );
            Upright( frames_, l + step, l + deep, z - rim, z + height + rim, steel * .7f );
            Upright( frames_, r + step, r + deep, z - rim, z + height + rim, steel * .7f );
            Flat( frames_, l + step, r + step, r + deep, l + deep, z - rim, steel * .5f );
            Flat( frames_, l + step, r + step, r + deep, l + deep, z + height + rim, steel * .5f );
        }

        void Screens()
        {
            screens_.clear();
            frames_.clear();
            pages_ = gCity3D::Pages();
            if ( pages_.size() > size_t( s_pages ) )
            {
                pages_.resize( s_pages );
            }
            write_ = !pages_.empty();
            if ( !write_ )
            {
                return;
            }

            // on walls at the end of long streets, and on some others
            struct Place { int score; eCoord left, right; REAL z; };
            std::vector< Place > places;
            for ( gCityGen::Wall const & w: zone_.walls )
            {
                eCoord p = eCoord( w.x0, w.y0 ) * scale_, q = eCoord( w.x1, w.y1 ) * scale_;
                Front const f = MakeFront( p, q, 0, 1, 1, w.low, w.height, w.inside );
                REAL const length = ( q - p ).Norm();
                if ( w.height < w.low + 9 || length < 10 )
                {
                    continue;
                }
                // how far one can see it from, straight ahead
                eCoord const middle = ( p + q ) * REAL( .5 );
                int run = 0;
                for ( ; run < 9; ++run )
                {
                    eCoord const at = middle + f.out * ( cell_ * ( run + REAL( .5 ) ) ) - ( q - p ) * REAL( .01 );
                    int const x = int( floor( at.x / cell_ ) ), y = int( floor( at.y / cell_ ) );
                    if ( w.low ? !zone_.HasFloor( x, y, w.low / gCityGen::FloorHeight ) : !Clear( x, y ) )
                    {
                        break;
                    }
                }
                if ( run == 0 )
                {
                    continue;
                }
                eCoord const right = eCoord( f.out.x, f.out.y ).Turn( 0, 1 );   // for who looks at the wall
                REAL const half = std::min( length - REAL( 1.5 ), REAL( 14 ) ) / 2;
                eCoord const m = middle + f.out * REAL( .55 );
                places.push_back( Place{ run * 8 + ( w.inside * 37 + w.height ) % 8, m - right * half, m + right * half, w.low + REAL( 3.6 ) } );
            }
            std::stable_sort( places.begin(), places.end(), []( Place const & a, Place const & b ) { return a.score > b.score; } );
            for ( Place const & place: places )
            {
                bool fine = screens_.size() < 9;
                for ( Screen const & other: screens_ )
                {
                    fine = fine && ( other.left - place.left ).Norm() > cell_ * REAL( 2.2 );
                }
                if ( fine )
                {
                    AddScreen( place.left, place.right, place.z );
                }
            }

            // over the street, in sight of both starts
            for ( gCityGen::Start const & start: zone_.starts )
            {
                int const x = int( start.x / zone_.cell ) + start.dx * 3, y = int( start.y / zone_.cell ) + start.dy * 3;
                int const sx = start.dy, sy = start.dx;     // to the sides
                bool const held = High( x + sx, y + sy ) && High( x - sx, y - sy ), top = High( x, y );
                eCoord const m = Corner( x + REAL( .5 ), y + REAL( .5 ) ), right = eCoord( start.dy, -start.dx ), ahead = eCoord( start.dx, start.dy );
                REAL const half = std::min( cell_ - 2, REAL( 14 ) ) / 2, z = held ? REAL( 8 ) : REAL( 11 );
                bool fine = !top;
                for ( Screen const & other: screens_ )
                {
                    // (the other start may look at the back of the same one)
                    fine = fine && ( ( other.left + other.right ) * REAL( .5 ) - m ).Norm() > 3;
                }
                if ( !fine )
                {
                    continue;
                }
                AddScreen( m - right * half, m + right * half, z );
                eCoord const other = m + ahead;
                AddScreen( other + right * half, other - right * half, z );
                if ( held )
                {
                    // it hangs on beams from wall to wall; the others float
                    for ( REAL h: { REAL( .4 ), half * 2 * 40 / 128 - REAL( .4 ) } )
                    {
                        eCoord const a = m + ahead * REAL( .5 ) - right * ( cell_ / 2 ), b = m + ahead * REAL( .5 ) + right * ( cell_ / 2 );
                        Upright( frames_, a, b, z + h - REAL( .12 ), z + h + REAL( .12 ), color_ * .3f );
                    }
                }
            }
        }

        // the pages of the screens, 128 by 40 lamps each
        void WriteNews()
        {
            news_->Box( 0, 0, 256, 512, Rgb{ 0, 0, 0 } );
            for ( size_t page = 0; page < pages_.size(); ++page )
            {
                Rgb const color = { float( pages_[ page ].rgb[0] ), float( pages_[ page ].rgb[1] ), float( pages_[ page ].rgb[2] ) };
                int const top = 512 - int( page ) * 80;
                auto lamp = [&]( int x, int y, Rgb const & c )     // y from the top
                {
                    int const px = x * 2, py = top - 2 - y * 2;
                    news_->Dot( px, py, c );
                    news_->Dot( px + 1, py, c * .75f );
                    news_->Dot( px, py + 1, c * .75f );
                    news_->Dot( px + 1, py + 1, c * .5f );
                };
                for ( int y = 0; y < 40; ++y )
                {
                    for ( int x = 0; x < 128; ++x )
                    {
                        bool const edge = y < 2 || y > 37;
                        lamp( x, y, edge ? color : color * .1f + Rgb{ .01f, .012f, .02f } );
                    }
                }

                // up to three lines of 20 letters; those with up to 10 are twice as big
                std::vector< std::string > lines( 1 );
                std::string word;
                std::string const text = Capitals( pages_[ page ].text.c_str() ) + ' ';
                for ( char c: text )
                {
                    if ( c != ' ' && c != '\n' )
                    {
                        word += c;
                        continue;
                    }
                    if ( !lines.back().empty() && lines.back().size() + 1 + word.size() > 20 )
                    {
                        lines.push_back( "" );
                    }
                    lines.back() += ( lines.back().empty() ? "" : " " ) + word;
                    word.clear();
                    if ( c == '\n' )
                    {
                        lines.push_back( "" );
                    }
                }
                lines.resize( std::min< size_t >( lines.size(), 3 ) );
                auto size = [&]( size_t line ) { return lines.size() < 3 && lines[ line ].size() <= 10 ? 2 : 1; };
                int high = -3;
                for ( size_t i = 0; i < lines.size(); ++i )
                {
                    high += 7 * size( i ) + 3;
                }
                int y0 = 21 - high / 2;
                for ( size_t i = 0; i < lines.size(); ++i )
                {
                    int const big = size( i );
                    int x0 = 64 - ( int( lines[i].size() ) * 6 - 1 ) * big / 2;
                    for ( unsigned char c: lines[i] )
                    {
                        WriteLetter( c, [&]( int x, int y )
                        {
                            for ( int b = 0; b < big * big; ++b )
                            {
                                int const lx = x0 + x * big + b % big, ly = y0 + y * big + b / big;
                                if ( lx >= 0 && lx < 128 && ly >= 2 && ly < 38 )
                                {
                                    lamp( lx, ly, i == 0 && lines.size() > 1 ? color * .7f + Rgb{ .3f, .3f, .3f } : Rgb{ 1, .97f, .9f } );
                                }
                            }
                        } );
                        x0 += 6 * big;
                    }
                    y0 += 7 * big + 3;
                }
            }
            news_->AllChanged();
        }

        template< class Dot > static void WriteLetter( unsigned char c, Dot dot )
        {
            // what is over it: ' ^ ~ or two dots
            static unsigned char const plain[] = "AAAAAA\0CEEEEIIII\0NOOOOO\0\0UUUUY\0\0";
            int accent = 0;
            if ( c >= 0xc0 && c < 0xe0 && plain[ c - 0xc0 ] )
            {
                accent = c == 0xd1 || c == 0xc3 || c == 0xd5 ? 2 : c == 0xdc || c == 0xc4 || c == 0xd6 || c == 0xcb || c == 0xcf ? 3 : c == 0xc7 ? 0 : 1;
                c = plain[ c - 0xc0 ];
            }
            for ( Letter const & letter: s_letters )
            {
                if ( static_cast< unsigned char >( letter.sign ) != c )
                {
                    continue;
                }
                for ( int y = 0; y < 7; ++y )
                {
                    for ( int x = 0; x < 5; ++x )
                    {
                        if ( letter.rows[y] >> ( 4 - x ) & 1 )
                        {
                            dot( x, y );
                        }
                    }
                }
            }
            if ( accent == 1 )
            {
                dot( 2, -2 );
                dot( 3, -3 );
            }
            for ( int x = 0; accent >= 2 && x < 5; ++x )
            {
                if ( accent == 2 ? x > 0 && x < 4 : x == 1 || x == 3 )
                {
                    dot( x, -2 );
                }
            }
        }

        void News( double now )
        {
            if ( screens_.empty() || pages_.empty() )
            {
                return;
            }
            news_->Select();
            if ( !news_->Loaded() )
            {
                return;
            }
            Mesh mesh;
            for ( size_t i = 0; i < screens_.size(); ++i )
            {
                Screen const & s = screens_[i];
                // the next page rolls in from below
                double const time = now / 4 + ( i % 3 ) * .33;
                int const page = ( int( std::fmod( time, 1e6 ) ) + int( i ) / 2 ) % pages_.size(), before = ( page + pages_.size() - 1 ) % pages_.size();
                REAL const in = std::min( 1.0, std::fmod( time, 1 ) * 10 );
                Rgb const white = { 1, 1, 1 };
                auto part = [&]( int which, REAL from, REAL to, REAL z0, REAL z1 )     // from and to: up from the bottom of the page
                {
                    REAL const bottom = 512 - ( which + 1 ) * 80, v0 = ( bottom + from * 80 ) / 512, v1 = ( bottom + to * 80 ) / 512;
                    Add( mesh, s.left.x, s.left.y, s.z + z0 * s.height, 0, v0, white );
                    Add( mesh, s.right.x, s.right.y, s.z + z0 * s.height, 1, v0, white );
                    Add( mesh, s.right.x, s.right.y, s.z + z1 * s.height, 1, v1, white );
                    Add( mesh, s.left.x, s.left.y, s.z + z1 * s.height, 0, v1, white );
                };
                part( page, 1 - in, 1, 0, in );
                if ( in < 1 )
                {
                    part( before, 0, 1 - in, in, 1 );
                }
            }
            Draw( mesh, true );
        }

        // ---- what is left of earlier crashes
        struct Wreck { eCoord place; REAL z, angle; int side; gRealColor color; };

        void Marks()
        {
            scars_.clear();
            wrecks_.clear();
            std::vector< gCity3D::Mark > const marks = gCity3D::Marks();
            for ( size_t i = 0; i < marks.size(); ++i )
            {
                gCity3D::Mark const & m = marks[i];
                gSeedRandom random( i * 977 + int( m.x * 13 + m.y * 7 ) );
                eCoord const at = eCoord( m.x, m.y ) * scale_;
                Rgb const color = { float( m.rgb[0] ), float( m.rgb[1] ), float( m.rgb[2] ) }, soot = color * .07f + Rgb{ .045f, .045f, .05f };
                REAL const z = m.z + REAL( .04 );
                // newer ones are darker
                float const fresh = .55f + .35f * ( i + 1 ) / marks.size();

                // soot, thinner towards its edge, with some sparks of the color that never went out
                int const corners = 10;
                eCoord ring[2][ corners ];
                for ( int j = 0; j < corners; ++j )
                {
                    REAL const a = j * 2 * M_PI / corners, r = REAL( random.Range( 16, 30 ) ) / 10;
                    ring[0][j] = at + eCoord( cos( a ), sin( a ) ) * ( r * REAL( .45 ) );
                    ring[1][j] = at + eCoord( cos( a ), sin( a ) ) * r;
                }
                for ( int j = 0; j < corners; ++j )
                {
                    int const k = ( j + 1 ) % corners;
                    Flat( scars_, at, ring[0][j], ring[0][k], at, z, soot, fresh );
                    for ( auto const & v: { std::make_pair( ring[0][j], fresh ), std::make_pair( ring[1][j], 0.f ), std::make_pair( ring[1][k], 0.f ), std::make_pair( ring[0][k], fresh ) } )
                    {
                        Add( scars_, v.first.x, v.first.y, z, 0, 0, soot, v.second );
                    }
                }
                for ( int j = 0; j < 9; ++j )
                {
                    // pieces, lying or standing on an edge
                    REAL const a = random.Range( 0, 628 ) / REAL( 100 ), r = random.Range( 3, 28 ) / REAL( 10 ), l = random.Range( 8, 32 ) / REAL( 100 );
                    eCoord const p = at + eCoord( cos( a ), sin( a ) ) * r, along = eCoord( cos( a * 3 ), sin( a * 3 ) ) * l;
                    Rgb const c = j % 3 ? color * .45f + Rgb{ .08f, .08f, .09f } : color;
                    if ( j % 2 )
                    {
                        Upright( scars_, p - along, p + along, m.z, m.z + l * REAL( 1.2 ), c );
                    }
                    else
                    {
                        eCoord const across = along.Turn( 0, REAL( .5 ) );
                        Flat( scars_, p - along, p - across, p + along, p + across, z + REAL( .02 ), c );
                    }
                }

                // a crash into a building leaves the cycle there, leaning on the wall
                REAL best = 5;
                Wreck wreck;
                for ( gCityGen::Wall const & w: zone_.walls )
                {
                    eCoord const p = eCoord( w.x0, w.y0 ) * scale_, q = eCoord( w.x1, w.y1 ) * scale_;
                    if ( fabs( w.low - m.z ) > 1 )
                    {
                        continue;
                    }
                    Front const f = MakeFront( p, q, 0, 1, 1, w.low, w.height, w.inside );
                    REAL const length = ( q - p ).Norm(), away = eCoord::F( f.out, at - p );
                    eCoord const along = ( q - p ) * ( 1 / length );
                    REAL const s = eCoord::F( along, at - p );
                    if ( away > REAL( -.5 ) && away < best && s > REAL( 1.5 ) && s < length - REAL( 1.5 ) )
                    {
                        best = away;
                        wreck.place = p + along * s + f.out * REAL( .75 );
                        wreck.angle = atan2( along.y, along.x ) * 180 / M_PI;
                        // (it leans to the wall)
                        wreck.side = along * f.out > 0 ? 1 : -1;
                    }
                }
                if ( best < 5 )
                {
                    wreck.z = m.z;
                    wreck.color.r_ = m.rgb[0] * REAL( .45 );
                    wreck.color.g_ = m.rgb[1] * REAL( .45 );
                    wreck.color.b_ = m.rgb[2] * REAL( .45 );
                    wrecks_.push_back( wreck );
                }
            }
        }

        void Wrecks( eCamera const * cam )
        {
            for ( Wreck const & w: wrecks_ )
            {
                if ( cam && ( cam->CameraPos() - w.place ).Norm() > 90 )
                {
                    continue;
                }
                glPushMatrix();
                glTranslatef( w.place.x, w.place.y, w.z );
                glRotatef( w.angle, 0, 0, 1 );
                glRotatef( 28 * w.side, 1, 0, 0 );
                glRotatef( 7, 0, 1, 0 );
                sg_RenderCycleModel3D( w.color, 40 );
                glPopMatrix();
            }
        }

        // ---- windows light up next to a cycle, and stay on for a moment behind it
        void Glow( eCamera const * cam )
        {
            Mesh windows[ s_styles ], stones;
            REAL const reach = 17;
            for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
            {
                gCycle const * cycle = dynamic_cast< gCycle const * >( se_PlayerNetIDs( i )->Object() );
                if ( !cycle || !cycle->Alive() || ( cam && ( cam->CameraPos() - cycle->Position() ).Norm() > 110 ) )
                {
                    continue;
                }
                eCoord const at = cycle->Position(), dir = cycle->Direction();
                Rgb const c = Rgb{ float( cycle->color_.r_ ), float( cycle->color_.g_ ), float( cycle->color_.b_ ) } * .75f + Rgb{ .25f, .25f, .22f };
                REAL const back = 4 + std::min( REAL( 26 ), cycle->Speed() * REAL( .9 ) ), front = 7, base = cycle->Base3D();
                for ( Front const & f: walls_ )
                {
                    REAL const away = eCoord::F( f.out, at - f.p );
                    if ( away <= 0 || away > reach || base < f.z0 - 1 || base > f.h )
                    {
                        continue;
                    }
                    REAL const length = ( f.q - f.p ).Norm();
                    if ( length < REAL( .1 ) )
                    {
                        continue;
                    }
                    eCoord const along = ( f.q - f.p ) * ( 1 / length );
                    REAL const s = eCoord::F( along, at - f.p ), way = eCoord::F( along, dir );
                    REAL const behind = way > REAL( .5 ) ? back : front, ahead = way < REAL( -.5 ) ? back : front;
                    REAL const strength = std::min( REAL( 1 ), ( 1 - away / reach ) * REAL( 1.6 ) ) * REAL( .8 );
                    auto light = [&]( REAL x ) { return float( strength * std::max( REAL( 0 ), x < s ? 1 - ( s - x ) / behind : 1 - ( x - s ) / ahead ) ); };
                    REAL const stops[3] = { std::max( REAL( 0 ), s - behind ), std::max( REAL( 0 ), std::min( length, s ) ), std::min( length, s + ahead ) };
                    REAL const high = std::min( f.h, base + 13 ), v = 1 / ( s_floor * s_floors );
                    float const up = 1 - ( high - base ) / 13;
                    eCoord const out = f.out * REAL( .05 );
                    for ( int j = 0; j < 2 && high > 1; ++j )
                    {
                        REAL const a = stops[j], b = stops[ j + 1 ];
                        if ( b - a < REAL( .01 ) )
                        {
                            continue;
                        }
                        eCoord const p = f.p + along * a + out, q = f.p + along * b + out;
                        REAL const u0 = f.u0 + ( f.u1 - f.u0 ) * a / length, u1 = f.u0 + ( f.u1 - f.u0 ) * b / length;
                        Mesh & mesh = windows[ f.style ];
                        Add( mesh, p.x, p.y, f.z0, u0, f.z0 * v, c, light( a ) );
                        Add( mesh, q.x, q.y, f.z0, u1, f.z0 * v, c, light( b ) );
                        Add( mesh, q.x, q.y, high, u1, high * v, c, light( b ) * up );
                        Add( mesh, p.x, p.y, high, u0, high * v, c, light( a ) * up );
                        if ( base < f.z0 + 1 )
                        {
                            REAL const floor = f.z0 + REAL( .04 );
                            eCoord const wide = f.out * REAL( 1.3 );
                            Add( stones, p.x, p.y, floor, 0, 0, c, light( a ) * .35f );
                            Add( stones, q.x, q.y, floor, 0, 0, c, light( b ) * .35f );
                            Add( stones, q.x + wide.x, q.y + wide.y, floor, 0, 0, c, light( b ) * .35f );
                            Add( stones, p.x + wide.x, p.y + wide.y, floor, 0, 0, c, light( a ) * .35f );
                        }
                    }
                }
            }
            Draw( stones, false );
            for ( int i = 0; i < s_styles; ++i )
            {
                if ( windows[i].empty() )
                {
                    continue;
                }
                masks_[i]->Select();
                if ( masks_[i]->Loaded() )
                {
                    Draw( windows[i], true );
                }
            }
            glDisable( GL_TEXTURE_2D );
        }

        gCityGen::Zone zone_;
        REAL scale_ = 1, cell_ = 1;         // meters per zone unit and per cell
        Rgb color_ = { 1, 1, 1 };

        Picture * facades_[ s_styles ] = {}, * masks_[ s_styles ] = {}, * news_ = 0;
        Window windows_[ s_styles ][ s_bays * s_floors ];
        std::vector< Blinking > blinking_;
        gSeedRandom chance_ = gSeedRandom( 1 );
        double nextBlink_ = 0;
        bool repaint_ = true, write_ = false;
        bool focus_ = false;    // the view all this is made for (FOCUS_3D)

        std::vector< Front > walls_;
        int count_ = -1;
        std::vector< Body > bodies_;
        Mesh fronts_[ s_styles ], bare_[ s_styles ], solid_, ground_, signs_, frames_, scars_;
        REAL heights_ = -1;     // tells if walls have changed
        std::vector< Screen > screens_;
        std::vector< gCity3D::Page > pages_;
        std::vector< Wreck > wrecks_;
    };

    City & TheCity()
    {
        static City city;
        return city;
    }
}

void gCityLook::Build( gCityGen::Zone const * zone, REAL multiplier, REAL const rgb[3] )
{
    TheCity().Build( zone, multiplier, rgb );
}

bool gCityLook::Shown()
{
    return TheCity().on;
}

void gCityLook::Render( eCamera const * cam )
{
    if ( TheCity().on )
    {
        TheCity().Render( cam );
    }
}

bool gCityLook::RenderPads( eCamera const * cam )
{
    if ( TheCity().on )
    {
        TheCity().Pads( cam );
    }
    return TheCity().on;
}

std::vector< std::pair< eCoord, int > > gCityLook::Pads()
{
    std::vector< std::pair< eCoord, int > > marks;
    if ( TheCity().on )
    {
        TheCity().PadMarks( marks );
    }
    return marks;
}

void gCityLook::PadColor( int kind, REAL rgb[3] )
{
    Rgb const c = City::PadColor( kind );
    rgb[0] = c.r;
    rgb[1] = c.g;
    rgb[2] = c.b;
}

std::vector< eCoord > const & gCityLook::Blocks()
{
    return TheCity().blocks;
}

void gCityLook::MapColor( REAL rgb[3] )
{
    Rgb const c = TheCity().Color() * .6f + Rgb{ .12f, .14f, .16f };
    rgb[0] = c.r;
    rgb[1] = c.g;
    rgb[2] = c.b;
}
#endif
