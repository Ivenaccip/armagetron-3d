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

#include "gScreen3D.h"

#ifndef DEDICATED

#include "rFont.h"
#include "rRender.h"
#include "rScreen.h"
#include "tColor.h"
#include "tString.h"
#include "uTouch.h"

#include <sstream>
#include <vector>

// the only item of the menu: gets all input and draws everything
class gScreenItem3D: public uMenuItem
{
public:
    gScreenItem3D( uMenu * menu, gScreen3D & screen ): uMenuItem( menu, tOutput( "" ) ), screen_( screen ) {}

    bool DisplayHelp( bool, REAL, REAL ) override { return false; }

    void Render( REAL, REAL, REAL, bool ) override
    {
        screen_.Draw();
        sr_ResetRenderState( true );
        rTextField::SetDefaultColor( tColor( 1, 1, 1, 1 ) );
        rTextField::SetBlendColor( tColor( 1, 1, 1, 1 ) );
    }

    bool Event( SDL_Event & event ) override
    {
        switch ( event.type )
        {
        case SDL_KEYDOWN:
            if ( event.key.keysym.sym == SDLK_ESCAPE )
            {
                return false; // the menu closes
            }
            screen_.Key( event.key.keysym.sym );
            return true;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            // (a mouse has no pointer in the menus, it would hit anything)
            if ( screen_.touch_ && event.button.button == SDL_BUTTON_LEFT && sr_screenWidth > 0 && sr_screenHeight > 0 )
            {
                screen_.Tap( event.button.x * 2.0f / sr_screenWidth - 1, 1 - event.button.y * 2.0f / sr_screenHeight,
                             event.type == SDL_MOUSEBUTTONDOWN );
            }
            return true;
        default:
            return false;
        }
    }

private:
    gScreen3D & screen_;
};

void gScreen3D::Show()
{
    uMenu menu( tOutput( "" ), false );
    gScreenItem3D item( &menu, *this );
    menu_ = &menu;
#if SDL_VERSION_ATLEAST(2,0,0)
    touch_ = su_TouchTaps( true );
#endif
    try
    {
        menu.Enter();
    }
    catch ( ... )
    {
#if SDL_VERSION_ATLEAST(2,0,0)
        su_TouchTaps( false );
#endif
        menu_ = nullptr;
        throw;
    }
#if SDL_VERSION_ATLEAST(2,0,0)
    su_TouchTaps( false );
#endif
    menu_ = nullptr;
}

void gScreen3D::Close()
{
    if ( menu_ )
    {
        menu_->Exit();
    }
}

float gScreen3D::Aspect()
{
    return sr_screenHeight > 0 ? float( sr_screenWidth ) / sr_screenHeight : 1.0f;
}

void gScreen3D::Flat()
{
    sr_ResetRenderState( true );
    glDisable( GL_DEPTH_TEST );
    glDisable( GL_CULL_FACE );
    glDisable( GL_LIGHTING );
    glDisable( GL_TEXTURE_2D );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
}

void gScreen3D::Box( float x0, float y0, float x1, float y1, Tint const & c, float bottom, float top )
{
    glDisable( GL_TEXTURE_2D );
    glBegin( GL_TRIANGLES );
    float const x[6] = { x0, x1, x1, x0, x1, x0 }, y[6] = { y0, y0, y1, y0, y1, y1 };
    for ( int i = 0; i < 6; ++i )
    {
        glColor4f( c.r, c.g, c.b, y[i] == y0 ? bottom : top );
        glVertex2f( x[i], y[i] );
    }
    glEnd();
}

void gScreen3D::Frame( float x0, float y0, float x1, float y1, Tint const & c, float alpha, float width )
{
    float const h = width * 2, w = h / Aspect();
    Box( x0, y0, x1, y0 + h, c, alpha );
    Box( x0, y1 - h, x1, y1, c, alpha );
    Box( x0, y0 + h, x0 + w, y1 - h, c, alpha );
    Box( x1 - w, y0 + h, x1, y1 - h, c, alpha );
}

void gScreen3D::Text( float x, float y, float height, char const * text, Tint const & c, int center, float maxWidth, float alpha )
{
    float const width = rTextField::GetTextLength( text, height, true );
    if ( width > maxWidth )
    {
        height *= maxWidth / width;
    }
    rTextField::SetDefaultColor( tColor( c.r, c.g, c.b, alpha ) );
    glColor4f( c.r, c.g, c.b, alpha );
    DisplayText( x, y, height, text, sr_fontMenu, center );
    glDisable( GL_TEXTURE_2D );
}

float gScreen3D::Lines( float x, float top, float height, char const * text, Tint const & c, float maxWidth )
{
    std::istringstream words{ std::string( text ) };
    std::string line, word;
    float y = top - height * .5f;
    while ( words >> word )
    {
        std::string const longer = line.empty() ? word : line + " " + word;
        if ( !line.empty() && rTextField::GetTextLength( longer, height, true ) > maxWidth )
        {
            Text( x, y, height, line.c_str(), c, 0, maxWidth );
            y -= height * 1.05f;
            line = word;
        }
        else
        {
            line = longer;
        }
    }
    if ( !line.empty() )
    {
        Text( x, y, height, line.c_str(), c, 0, maxWidth );
        y -= height * 1.05f;
    }
    return y + height * .5f;
}

#endif
