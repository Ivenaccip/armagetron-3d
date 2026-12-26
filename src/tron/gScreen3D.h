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

#ifndef ArmageTron_SCREEN3D_H
#define ArmageTron_SCREEN3D_H

// 3D fork: menu screens that draw all of themselves, and where things can be touched

#include "defs.h"

#ifndef DEDICATED

#include "uMenu.h"

class gScreen3D
{
public:
    gScreen3D() {}
    virtual ~gScreen3D() {}

    //! shows the screen until Close() or until the player goes back
    void Show();

protected:
    void Close();

    virtual void Draw() = 0;

    //! a key; escape closes the screen before it gets here
    virtual void Key( SDL_Keycode key ) = 0;

    //! a touch, in the coordinates of the screen (-1 to 1, upwards). down: it began,
    //! or ended there
    virtual void Tap( float x, float y, bool down ) = 0;

    struct Tint { float r, g, b; };

    //! width of the screen, in heights
    static float Aspect();

    //! prepares for flat drawing, everything on top of what is there
    static void Flat();

    //! a rectangle, alpha at the bottom and at the top
    static void Box( float x0, float y0, float x1, float y1, Tint const & color, float bottom, float top );
    static void Box( float x0, float y0, float x1, float y1, Tint const & color, float alpha ) { Box( x0, y0, x1, y1, color, alpha, alpha ); }

    //! its outline; width in screen heights
    static void Frame( float x0, float y0, float x1, float y1, Tint const & color, float alpha, float width );

    //! one line of text, not wider than maxWidth; y is its middle. center: -1 left, 0 centered
    static void Text( float x, float y, float height, char const * text, Tint const & color, int center = 0, float maxWidth = 2, float alpha = 1 );

    //! text in several centered lines, from the top down. Returns the bottom
    static float Lines( float x, float top, float height, char const * text, Tint const & color, float maxWidth );

private:
    friend class gScreenItem3D;

    uMenu * menu_ = nullptr;
    bool touch_ = false;    // there is a touch screen
};

#endif

#endif
