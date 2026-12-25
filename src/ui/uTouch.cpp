/*
3D fork, Android: on-screen touch controls (ENABLE_TOUCH 4).

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.
*/

#include "uTouch.h"

#ifndef DEDICATED
#if SDL_VERSION_ATLEAST(2,0,0)

#include "rGL.h"
#include "rScreen.h"
#include "rFont.h"
#include "rSysdep.h"
#include "rRender.h"
#include "tConfiguration.h"
#include "uInput.h"
#include "uMenu.h"
#include <cstring>
#include <map>

static float su_touchAlpha = .35f;
static tSettingItem< float > su_touchAlphaConf( "TOUCH_ALPHA", su_touchAlpha );

namespace
{
enum Icon { LEFT, RIGHT, UP, DOWN, TEXT };

// Buttons are measured in screen heights, from the edge named by side
// (-1: left, 0: middle, 1: right), so they keep their size on any screen.
struct Button
{
    int side;
    float x, y, w, h;       // centre (x from the side, y from the top) and size
    float touchW, touchH;   // size of the area that reacts, around the centre
    Icon icon;
    char const * label;
    SDL_Scancode scancode;
    SDL_Keycode key;
};

// The radar fills the top right corner, down to almost half the screen,
// and the team score is right below it.
Button const gameButtons[] =
{
    { -1, .22f, .80f, .30f, .30f, .44f, .36f, LEFT,  "",         SDL_SCANCODE_LEFT,  SDLK_LEFT },
    {  1, .22f, .80f, .30f, .30f, .44f, .36f, RIGHT, "",         SDL_SCANCODE_RIGHT, SDLK_RIGHT },
    { -1, .54f, .69f, .24f, .13f, .20f, .16f, TEXT,  "FRENO",    SDL_SCANCODE_DOWN,  SDLK_DOWN },
    {  1, .54f, .69f, .24f, .13f, .20f, .16f, TEXT,  "SALTO",    SDL_SCANCODE_SPACE, SDLK_SPACE },
    {  1, .54f, .86f, .24f, .15f, .20f, .18f, TEXT,  "DERRAPE",  SDL_SCANCODE_LCTRL, SDLK_LCTRL },
    { -1, .54f, .86f, .24f, .15f, .20f, .18f, TEXT,  "CAMARA",   SDL_SCANCODE_N,     SDLK_n },
    { -1, .11f, .08f, .18f, .11f, .24f, .17f, TEXT,  "MENU",     SDL_SCANCODE_ESCAPE, SDLK_ESCAPE },
};

Button const menuButtons[] =
{
    { -1, .16f, .56f, .22f, .18f, .28f, .21f, UP,    "",      SDL_SCANCODE_UP,     SDLK_UP },
    { -1, .16f, .80f, .22f, .18f, .28f, .21f, DOWN,  "",      SDL_SCANCODE_DOWN,   SDLK_DOWN },
    {  1, .42f, .56f, .20f, .18f, .23f, .21f, LEFT,  "",      SDL_SCANCODE_LEFT,   SDLK_LEFT },
    {  1, .16f, .56f, .20f, .18f, .23f, .21f, RIGHT, "",      SDL_SCANCODE_RIGHT,  SDLK_RIGHT },
    {  1, .29f, .80f, .46f, .18f, .49f, .21f, TEXT,  "OK",    SDL_SCANCODE_RETURN, SDLK_RETURN },
    { -1, .16f, .10f, .24f, .13f, .30f, .20f, TEXT,  "ATRAS", SDL_SCANCODE_ESCAPE, SDLK_ESCAPE },
};

struct Layout { Button const * buttons; int count; };

Layout CurrentLayout()
{
    if ( uMenu::MenuActive() )
        return { menuButtons, int( sizeof( menuButtons ) / sizeof( Button ) ) };
    return { gameButtons, int( sizeof( gameButtons ) / sizeof( Button ) ) };
}

float Aspect()
{
    return sr_screenHeight > 0 ? float( sr_screenWidth ) / sr_screenHeight : 1.0f;
}

float CentreX( Button const & b )
{
    return b.side < 0 ? b.x : b.side > 0 ? Aspect() - b.x : Aspect() / 2 + b.x;
}

// key held down by each finger. The release goes to the same key, even if the
// finger moved or a menu opened in between.
std::map< SDL_FingerID, Button const * > held;

void MakeKey( SDL_Event & event, Button const & b, bool down )
{
    Uint32 const timestamp = event.common.timestamp;
    memset( &event, 0, sizeof( event ) );
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.timestamp = timestamp;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.scancode = b.scancode;
    event.key.keysym.sym = b.key;
}

// draws in the coordinates of the buttons: x in 0..aspect, y in 0..1 from the top
void Vertex( float x, float y )
{
    glVertex2f( x / Aspect() * 2 - 1, 1 - y * 2 );
}

void Triangle( float x, float y, float dx, float dy, float size )
{
    BeginTriangles();
    Vertex( x + dx * size, y + dy * size );
    Vertex( x - dx * size * .6f - dy * size, y - dy * size * .6f + dx * size );
    Vertex( x - dx * size * .6f + dy * size, y - dy * size * .6f - dx * size );
    RenderEnd();
}

void RenderTouch()
{
    if ( su_TouchMode() != 4 || !sr_glOut )
        return;

    sr_ResetRenderState( true );
    glDisable( GL_DEPTH_TEST );
    glDisable( GL_CULL_FACE );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );

    Layout const layout = CurrentLayout();
    for ( int i = 0; i < layout.count; ++i )
    {
        Button const & b = layout.buttons[i];
        bool pressed = false;
        for ( auto const & finger : held )
            pressed |= finger.second == &b;

        float const x = CentreX( b ), w = b.w / 2, h = b.h / 2;
        float const alpha = pressed ? .8f : su_touchAlpha;

        glDisable( GL_TEXTURE_2D );
        glColor4f( .1f, .25f, .45f, alpha );
        BeginQuads();
        Vertex( x - w, b.y - h );
        Vertex( x + w, b.y - h );
        Vertex( x + w, b.y + h );
        Vertex( x - w, b.y + h );
        RenderEnd();

        glColor4f( 1, 1, 1, alpha + .2f );
        switch ( b.icon )
        {
        case LEFT:  Triangle( x, b.y, -1, 0, b.h * .28f ); break;
        case RIGHT: Triangle( x, b.y, 1, 0, b.h * .28f ); break;
        case UP:    Triangle( x, b.y, 0, -1, b.h * .28f ); break;
        case DOWN:  Triangle( x, b.y, 0, 1, b.h * .28f ); break;
        case TEXT:
            DisplayTextAutoWidth( x / Aspect() * 2 - 1, 1 - b.y * 2, b.label, .075f, 0 );
            break;
        }
    }
    glColor4f( 1, 1, 1, 1 );
}

rPerFrameTask touchTask( &RenderTouch );
}

bool su_TouchTranslate( SDL_Event & event )
{
    if ( su_TouchMode() != 4 )
        return true;

    switch ( event.type )
    {
    // the back button of the phone
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        if ( event.key.keysym.sym == SDLK_AC_BACK )
        {
            event.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
            event.key.keysym.sym = SDLK_ESCAPE;
        }
        return true;
    case SDL_FINGERDOWN:
    {
        float const x = event.tfinger.x * Aspect(), y = event.tfinger.y;
        Layout const layout = CurrentLayout();
        for ( int i = 0; i < layout.count; ++i )
        {
            Button const & b = layout.buttons[i];
            if ( fabsf( x - CentreX( b ) ) <= b.touchW / 2 && fabsf( y - b.y ) <= b.touchH / 2 )
            {
                held[ event.tfinger.fingerId ] = &b;
                MakeKey( event, b, true );
                return true;
            }
        }
        return false;
    }
    case SDL_FINGERUP:
    {
        auto const finger = held.find( event.tfinger.fingerId );
        if ( finger == held.end() )
            return false;
        Button const & b = *finger->second;
        held.erase( finger );
        MakeKey( event, b, false );
        return true;
    }
    case SDL_FINGERMOTION:
        return false;
    // SDL also reports fingers as a mouse; those would count twice
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        return event.button.which != SDL_TOUCH_MOUSEID;
    case SDL_MOUSEMOTION:
        return event.motion.which != SDL_TOUCH_MOUSEID;
    default:
        return true;
    }
}

#endif
#endif
