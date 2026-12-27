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

#include "eAdvWall.h"
#include "eCamera.h"
#include "ePlayer.h"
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
            repaint_ = repaint_ || color.r != color_.r || color.g != color_.g || color.b != color_.b;
            color_ = color;
            heights_ = -1;

            int const n = zone_.size;
            for ( int y = 0; y < n; ++y )
            {
                for ( int x = 0, begin = -1; x <= n; ++x )
                {
                    bool const solid = Solid( x, y );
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
            Streets();
            Screens();
            Marks();
        }

        Rgb Color() const { return color_; }

        void Render( eCamera const * cam )
        {
            RenderEnd( true );
            double const now = tSysTimeFloat();
            Paint();
            Blink( now );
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
            Draw( frames_, false );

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
            News( now );
            Wrecks( cam );
            glEnable( GL_TEXTURE_2D );
            glEnable( GL_BLEND );
            glColor4f( 1, 1, 1, 1 );
        }

    private:
        bool Solid( int x, int y ) const
        {
            return x >= 0 && y >= 0 && x < zone_.size && y < zone_.size && zone_.At( x, y ).kind == gCityGen::Building;
        }

        // ground to drive on, not under or on anything
        bool Clear( int x, int y ) const
        {
            if ( x < 0 || y < 0 || x >= zone_.size || y >= zone_.size )
            {
                return false;
            }
            gCityGen::Cell const & c = zone_.At( x, y );
            return c.kind != gCityGen::Building && c.kind != gCityGen::Ramp && c.floor == 0;
        }

        bool Inside( int x, int y ) const { return x >= 0 && y >= 0 && x < zone_.size && y < zone_.size; }
        bool Way( int x, int y ) const { return Inside( x, y ) && !Solid( x, y ); }
        eCoord Corner( REAL x, REAL y ) const { return eCoord( x * cell_, y * cell_ ); }

        // ---- the windows
        struct Window { bool on; int look; };
        struct Blinking { double at; int style, window; bool on; };

        Rgb Shine( int look ) const
        {
            static Rgb const lights[6] = { { 1, .84f, .52f }, { 1, .9f, .68f }, { .95f, .74f, .42f }, { .8f, .92f, 1 }, { 1, .84f, .52f }, { .62f, .8f, 1 } };
            return lights[ look % 6 ];
        }

        void PaintWindow( Picture & picture, int style, int bay, int floor, bool lit, int look, bool all )
        {
            int const x = bay * s_tile, y = floor * s_tile;
            Rgb const black = { 0, 0, 0 };
            Rgb const wall = all ? black : color_ * .17f + Rgb{ .035f, .04f, .05f };
            Rgb const line = all ? black : color_ * .42f;
            Rgb const glass = all ? black : color_ * .05f + Rgb{ .015f, .025f, .045f };
            Rgb const shine = all ? Rgb{ 1, 1, 1 } : Shine( look );
            picture.Box( x, y, x + s_tile, y + s_tile, wall );

            if ( floor == 0 )
            {
                // the street floor: shops and entrances
                picture.Box( x, y + 29, x + s_tile, y + 31, line );
                if ( bay % 4 == 1 )
                {
                    // an entrance: two doors, light behind them, a roof
                    picture.Box( x + 5, y, x + 27, y + 24, line );
                    for ( int dy = 0; dy < 22; ++dy )
                    {
                        picture.Box( x + 7, y + dy, x + 25, y + dy + 1, shine * ( .62f + .016f * dy ) );
                    }
                    picture.Box( x + 15, y, x + 17, y + 18, all ? black : wall );
                    picture.Box( x + 7, y + 17, x + 25, y + 18, all ? black : wall );
                    picture.Box( x + 13, y + 7, x + 14, y + 11, black );
                    picture.Box( x + 18, y + 7, x + 19, y + 11, black );
                    picture.Box( x + 2, y + 24, x + 30, y + 27, all ? Rgb{ 1, 1, 1 } : color_ * .8f + Rgb{ .2f, .2f, .2f } );
                }
                else if ( bay % 4 == 3 )
                {
                    // plain wall with pillars
                    picture.Box( x + 3, y, x + 6, y + 29, line * .6f );
                    picture.Box( x + 26, y, x + 29, y + 29, line * .6f );
                }
                else
                {
                    // a shop: a wide window and a sign
                    picture.Box( x + 1, y + 3, x + 31, y + 21, line );
                    for ( int dy = 5; dy < 20; ++dy )
                    {
                        picture.Box( x + 3, y + dy, x + 29, y + dy + 1, lit ? shine * ( .35f + .02f * dy ) : glass );
                    }
                    for ( int i = 0; i < 4; ++i )
                    {
                        // things for sale
                        picture.Box( x + 4 + i * 6, y + 5, x + 8 + i * 6, y + 8 + ( look * ( i + 3 ) ) % 5, lit ? shine * .12f : glass * .5f );
                    }
                    picture.Box( x + 4, y + 23, x + 28, y + 27, all ? Rgb{ .6f, .6f, .6f } : ( look % 2 ? color_ : Rgb{ .9f, .3f, .55f } ) * ( lit ? .85f : .3f ) );
                }
                return;
            }

            picture.Box( x, y, x + s_tile, y + 1, line );
            auto pane = [&]( int x0, int y0, int x1, int y1 )
            {
                picture.Box( x + x0 - 1, y + y0 - 1, x + x1 + 1, y + y1 + 1, line * .8f );
                for ( int dy = y0; dy < y1; ++dy )
                {
                    float const up = float( dy - y0 ) / ( y1 - y0 );
                    picture.Box( x + x0, y + dy, x + x1, y + dy + 1, lit ? shine * ( .6f + .4f * up ) : glass * ( 1 + up ) );
                }
                if ( lit && look % 5 == 0 )
                {
                    // half closed blinds
                    for ( int dy = ( y0 + y1 ) / 2; dy < y1; dy += 2 )
                    {
                        picture.Box( x + x0, y + dy, x + x1, y + dy + 1, shine * .45f );
                    }
                }
                if ( lit && look % 7 == 3 )
                {
                    // somebody
                    int const m = ( x0 + x1 ) / 2;
                    picture.Box( x + m - 2, y + y0, x + m + 2, y + y0 + 7, shine * .15f );
                    picture.Box( x + m - 1, y + y0 + 7, x + m + 1, y + y0 + 10, shine * .15f );
                }
            };
            switch ( style )
            {
            case 0:     // homes
                pane( 7, 9, 15, 25 );
                pane( 17, 9, 25, 25 );
                break;
            case 1:     // offices, bands of glass
                pane( 1, 10, 31, 24 );
                break;
            default:    // towers, high and narrow
                pane( 4, 4, 13, 29 );
                pane( 19, 4, 28, 29 );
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
                        PaintWindow( *facades_[i], i, w % s_bays, w / s_bays, windows_[i][w].on, windows_[i][w].look, false );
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

        // ---- the buildings
        static int Style( gCityGen::Cell const & c )
        {
            // towers are high
            return c.height > 24 ? 1 + c.lot / 2 % 2 : c.lot / 2 % 3 == 2 ? 1 : c.lot / 2 % 3;
        }
        static REAL Shift( gCityGen::Cell const & c ) { return ( c.lot / 8 % s_bays ) / REAL( s_bays ); }

        struct Front { eCoord p, q, out; REAL u0, u1, h; int style; Rgb shade; };

        // begin and end: where the wall is in the whole front, in meters; length: of that
        Front MakeFront( eCoord const & p, eCoord const & q, REAL begin, REAL end, REAL length, REAL h, int inside ) const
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
            f.h = h;
            f.style = Style( c );
            f.shade = Rgb{ 1, 1, 1 } * ( fabs( f.out.x ) > .5 ? 1.f : .8f );
            return f;
        }

        void AddFront( Front const & f, REAL z0, bool street )
        {
            REAL const v = 1 / ( s_floor * s_floors );
            Rgb const top = f.shade * .8f, bare = ( color_ * .2f + Rgb{ .04f, .05f, .06f } );
            Mesh & mesh = fronts_[ f.style ];
            Add( mesh, f.p.x, f.p.y, z0, f.u0, z0 * v, f.shade );
            Add( mesh, f.q.x, f.q.y, z0, f.u1, z0 * v, f.shade );
            Add( mesh, f.q.x, f.q.y, f.h, f.u1, f.h * v, top );
            Add( mesh, f.p.x, f.p.y, f.h, f.u0, f.h * v, top );
            Upright( bare_[ f.style ], f.p, f.q, z0, f.h, Rgb{ bare.r * f.shade.r, bare.g * f.shade.g, bare.b * f.shade.b } );
            // the edge of the roof shines
            eCoord const out = f.out * REAL( .06 );
            Upright( solid_, f.p + out, f.q + out, f.h - REAL( .3 ), f.h, color_ * .85f );
            if ( street && z0 == 0 )
            {
                eCoord const curb = f.out * REAL( .05 );
                Upright( solid_, f.p + curb, f.q + curb, 0, REAL( .18 ), color_ * .6f );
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
            if ( heights == heights_ && count == int( walls_.size() ) )
            {
                return;
            }
            heights_ = heights;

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
                walls_.push_back( MakeFront( wall->EndPoint( 0 ), wall->EndPoint( 1 ), wall->Begin(), wall->End(), wall->CityLength(), h, inside ) );
                AddFront( walls_.back(), 0, true );
            }

            // roofs, and the walls over the roofs next door. Not where a wall is down: what is
            // behind it would hang in the air
            for ( bool more = true; more; )
            {
                more = false;
                for ( int c = 0; c < n * n; ++c )
                {
                    for ( int next: { c - 1, c + 1, c - n, c + n } )
                    {
                        if ( low[c] && zone_.cells[c].lot && next >= 0 && next < n * n && !low[ next ] && zone_.cells[ next ].lot == zone_.cells[c].lot )
                        {
                            low[ next ] = 1;
                            more = true;
                        }
                    }
                }
            }
            for ( int c = 0; c < n * n; ++c )
            {
                gCityGen::Cell const & cell = zone_.cells[c];
                if ( cell.kind != gCityGen::Building || low[c] )
                {
                    continue;
                }
                int const x = c % n, y = c / n;
                Flat( solid_, Corner( x, y ), Corner( x + 1, y ), Corner( x + 1, y + 1 ), Corner( x, y + 1 ), cell.height, color_ * .13f + Rgb{ .02f, .025f, .03f } );
                eCoord const ends[4][2] =
                {
                    { Corner( x + 1, y ), Corner( x + 1, y + 1 ) }, { Corner( x, y + 1 ), Corner( x + 1, y + 1 ) },
                    { Corner( x, y ), Corner( x, y + 1 ) }, { Corner( x, y ), Corner( x + 1, y ) },
                };
                int const next[4] = { c + 1, c + n, c - 1, c - n };
                for ( int i = 0; i < 4; ++i )
                {
                    gCityGen::Cell const & other = zone_.cells[ next[i] ];
                    if ( other.kind == gCityGen::Building && other.height < cell.height )
                    {
                        AddFront( MakeFront( ends[i][0], ends[i][1], 0, cell_, cell_, cell.height, c ), low[ next[i] ] ? 0 : other.height, false );
                    }
                }
            }
        }

        // ---- the streets: sidewalks, lines in the middle, crossings
        void Streets()
        {
            ground_.clear();
            int const n = zone_.size;
            Rgb const paint = color_ * .3f + Rgb{ .55f, .58f, .62f }, stone = color_ * .3f + Rgb{ .14f, .15f, .17f };
            REAL const z = REAL( .02 ), side = REAL( 1.3 );
            for ( gCityGen::Wall const & w: zone_.walls )
            {
                eCoord const p = eCoord( w.x0, w.y0 ) * scale_, q = eCoord( w.x1, w.y1 ) * scale_;
                Front const f = MakeFront( p, q, 0, 1, 1, 1, w.inside );
                eCoord const out = f.out * side, edge = f.out * REAL( .12 );
                Flat( ground_, p, q, q + out, p + out, z, stone, .8f );
                Flat( ground_, p + out, q + out, q + out + edge, p + out + edge, z, paint, .6f );
            }

            // straight on: 1 from south to north, 2 from west to east; 0: a crossing, a corner, a square
            auto straight = [&]( int x, int y )
            {
                if ( !Clear( x, y ) )
                {
                    return 0;
                }
                bool const v = Way( x, y - 1 ) && Way( x, y + 1 ), h = Way( x - 1, y ) && Way( x + 1, y );
                bool const v1 = Way( x, y - 1 ) || Way( x, y + 1 ), h1 = Way( x - 1, y ) || Way( x + 1, y );
                return v && !h1 ? 1 : h && !v1 ? 2 : 0;
            };
            for ( int y = 0; y < n; ++y )
            {
                for ( int x = 0; x < n; ++x )
                {
                    int const way = straight( x, y );
                    if ( !way )
                    {
                        continue;
                    }
                    eCoord const along = way == 1 ? eCoord( 0, 1 ) : eCoord( 1, 0 ), across = way == 1 ? eCoord( 1, 0 ) : eCoord( 0, 1 );
                    eCoord const middle = Corner( x + REAL( .5 ), y + REAL( .5 ) );
                    auto stripe = [&]( REAL at, REAL aside, REAL halfLength, REAL halfWidth, float alpha )
                    {
                        eCoord const m = middle + along * at + across * aside, a = along * halfLength, b = across * halfWidth;
                        Flat( ground_, m - a - b, m + a - b, m + a + b, m - a + b, z, paint, alpha );
                    };
                    for ( int i = -1; i <= 1; ++i )
                    {
                        stripe( i * cell_ / 3, 0, cell_ / 12, REAL( .11 ), .55f );
                    }
                    // where people cross
                    for ( int end = -1; end <= 1; end += 2 )
                    {
                        int const nx = x + end * int( along.x ), ny = y + end * int( along.y );
                        if ( Clear( nx, ny ) && straight( nx, ny ) == 0 && nx > 0 && ny > 0 && nx < n - 1 && ny < n - 1 )
                        {
                            for ( REAL aside = -cell_ / 2 + side + REAL( .9 ); aside < cell_ / 2 - side - REAL( .4 ); aside += REAL( 1.2 ) )
                            {
                                stripe( end * ( cell_ / 2 - REAL( 1.2 ) ), aside, 1, REAL( .3 ), .32f );
                            }
                        }
                    }
                }
            }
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
                Front const f = MakeFront( p, q, 0, 1, 1, 1, w.inside );
                REAL const length = ( q - p ).Norm();
                if ( w.height < 10 || length < 10 )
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
                    if ( !Way( x, y ) || zone_.At( x, y ).floor )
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
                places.push_back( Place{ run * 8 + ( w.inside * 37 + w.height ) % 8, m - right * half, m + right * half, REAL( 4.6 ) } );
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

            // over the street, where the two start
            for ( gCityGen::Start const & start: zone_.starts )
            {
                for ( int i = 2; i < 6; ++i )
                {
                    int const x = int( start.x / zone_.cell ) + start.dx * i, y = int( start.y / zone_.cell ) + start.dy * i;
                    int const sx = start.dy, sy = start.dx;     // to the sides
                    if ( !Clear( x, y ) || !Solid( x + sx, y + sy ) || !Solid( x - sx, y - sy ) )
                    {
                        continue;
                    }
                    eCoord const m = Corner( x + REAL( .5 ), y + REAL( .5 ) ), right = eCoord( start.dy, -start.dx ), ahead = eCoord( start.dx, start.dy );
                    REAL const half = std::min( cell_ - 2, REAL( 14 ) ) / 2, z = REAL( 7.5 );
                    AddScreen( m - right * half, m + right * half, z );
                    eCoord const other = m + ahead;
                    AddScreen( other + right * half, other - right * half, z );
                    // it hangs on beams from wall to wall
                    for ( REAL h: { REAL( .4 ), half * 2 * 40 / 128 - REAL( .4 ) } )
                    {
                        eCoord const a = m + ahead * REAL( .5 ) - right * ( cell_ / 2 ), b = m + ahead * REAL( .5 ) + right * ( cell_ / 2 );
                        Upright( frames_, a, b, z + h - REAL( .12 ), z + h + REAL( .12 ), color_ * .3f );
                    }
                    break;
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
                    Front const f = MakeFront( p, q, 0, 1, 1, 1, w.inside );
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
                if ( best < 5 && m.z < 1 )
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
                    if ( away <= 0 || away > reach )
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
                        Add( mesh, p.x, p.y, 0, u0, 0, c, light( a ) );
                        Add( mesh, q.x, q.y, 0, u1, 0, c, light( b ) );
                        Add( mesh, q.x, q.y, high, u1, high * v, c, light( b ) * up );
                        Add( mesh, p.x, p.y, high, u0, high * v, c, light( a ) * up );
                        if ( base < 1 )
                        {
                            eCoord const wide = f.out * REAL( 1.3 );
                            Add( stones, p.x, p.y, .03, 0, 0, c, light( a ) * .35f );
                            Add( stones, q.x, q.y, .03, 0, 0, c, light( b ) * .35f );
                            Add( stones, q.x + wide.x, q.y + wide.y, .03, 0, 0, c, light( b ) * .35f );
                            Add( stones, p.x + wide.x, p.y + wide.y, .03, 0, 0, c, light( a ) * .35f );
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

        std::vector< Front > walls_;
        Mesh fronts_[ s_styles ], bare_[ s_styles ], solid_, ground_, frames_, scars_;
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
