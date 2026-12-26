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
#include <cmath>
#include <cstring>
#include <deque>
#include <map>

static float su_touchAlpha = .35f;
static tSettingItem< float > su_touchAlphaConf( "TOUCH_ALPHA", su_touchAlpha );

// how far the thumb has to move from where it came down to turn, in radii of the circle pad
static REAL su_touchTurn = .5f;
static tConfItem< REAL > su_touchTurnConf( "TOUCH_TURN_DISTANCE", su_touchTurn );

// its name up to version 0.9: phones have the old, longer distance saved under it
static REAL su_touchTurnOld = .7f;
static tSettingItem< REAL > su_touchTurnOldConf( "TOUCH_TURN", su_touchTurnOld );

REAL & su_TouchTurn()
{
    return su_touchTurn;
}

namespace
{
// Everything is measured in screen heights, from the edge named by side
// (-1: left, 1: right), so it keeps its size on any screen. y goes down from the top.
struct Button
{
    int side;
    float x, y, r;          // centre and radius; r = 0: the wide button at the top
    float touch;            // radius of the area that reacts
    char const * letter;
    char const * label;
    float red, green, blue;
    SDL_Scancode scancode;
    SDL_Keycode key;
};

// The radar fills the top right corner, down to almost half the screen,
// and the team score is right below it.
Button gameButtons[] =
{
    {  1, .17f, .65f, .115f, .18f, "A", "FRENO",   .75f, .12f, .15f, SDL_SCANCODE_DOWN,   SDLK_DOWN },
    {  1, .43f, .82f, .115f, .18f, "B", "SALTO",   .80f, .62f, .08f, SDL_SCANCODE_SPACE,  SDLK_SPACE },
    { -1, .11f, .08f, 0,     .15f, "",  "MENU",    .10f, .25f, .45f, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE },
};

Button const menuButtons[] =
{
    {  1, .17f, .65f, .115f, .18f, "A", "OK",      .75f, .12f, .15f, SDL_SCANCODE_RETURN, SDLK_RETURN },
    {  1, .43f, .82f, .115f, .18f, "B", "ATRAS",   .80f, .62f, .08f, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE },
};

Button const tapButtons[] =
{
    { -1, .13f, .075f, 0,    .15f, "",  "ATRAS",   .10f, .25f, .45f, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE },
};

// a menu where things are touched directly
bool su_taps = false;
bool Tapping()
{
    return su_taps && uMenu::MenuActive();
}

struct Layout { Button const * buttons; int count; };

Layout CurrentLayout()
{
    if ( Tapping() )
        return { tapButtons, 1 };
    if ( uMenu::MenuActive() )
        return { menuButtons, int( sizeof( menuButtons ) / sizeof( Button ) ) };
    return { gameButtons, int( sizeof( gameButtons ) / sizeof( Button ) ) };
}

// The circle pad, at the bottom left
float const padX = .28f, padY = .74f, padR = .19f, padKnob = .105f;
float const padTouchX = .34f, padTouchY = .32f; // half the size of the area that reacts

float const padUp = .55f; // how far the thumb has to move up for more speed

enum { PAD_LEFT = 1, PAD_RIGHT = 2, PAD_UP = 4, PAD_DOWN = 8 };
struct PadKey { unsigned bit; SDL_Scancode scancode; SDL_Keycode key; char const * name; };
PadKey const padKeys[] =
{
    { PAD_LEFT,  SDL_SCANCODE_LEFT,  SDLK_LEFT,  "$touch_pad_left" },
    { PAD_RIGHT, SDL_SCANCODE_RIGHT, SDLK_RIGHT, "$touch_pad_right" },
    { PAD_UP,    SDL_SCANCODE_UP,    SDLK_UP,    "$touch_pad_up" },
    { PAD_DOWN,  SDL_SCANCODE_DOWN,  SDLK_DOWN,  "$touch_pad_down" },
};

// The keys for a position of the pad (length up to 1, y down). A key needs a clear push,
// and is kept until the pad is well on its way back, so a shaky thumb does not turn twice.
unsigned PadKeysAt( float x, float y, unsigned held, bool menu )
{
    float const ax = fabsf( x ), ay = fabsf( y );
    unsigned const sideways = x < 0 ? PAD_LEFT : PAD_RIGHT, along = y < 0 ? PAD_UP : PAD_DOWN;

    if ( menu ) // one direction at a time
    {
        if ( sqrtf( x * x + y * y ) < ( held ? .3f : .5f ) )
            return 0;
        float const keep = 1.3f;
        bool const across = ( held & ( PAD_LEFT | PAD_RIGHT ) ) ? ax * keep > ay :
                            held ? ax > ay * keep : ax > ay;
        return across ? sideways : along;
    }

    // in a round: left and right turn; up burns nitro as long as it is held, also in turns. It
    // has to be clearly up, so a thumb that swings sideways does not start it
    unsigned keys = ax > ( ( held & sideways ) ? su_touchTurn * .5f : su_touchTurn ) ? sideways : 0;
    if ( y < ( ( held & PAD_UP ) ? -padUp * .5f : -padUp ) && ( ( held & PAD_UP ) || ay > ax * 1.3f ) )
        keys |= PAD_UP;
    return keys;
}

// how far up, and down, the pad can be pushed in a round
float const padUpReach = padUp * 1.3f, padDownReach = .1f;

// how far from its middle the pad can be pushed
float PadReach( bool menu )
{
    return menu ? 1 : su_touchTurn * 1.2f;
}

// What each finger holds: a button, or the pad. The release goes to the same keys, even
// if the finger moved or a menu opened in between.
struct Finger
{
    Button const * button;  // null: the pad
    bool menu;              // pad: used in a menu
    float originX, originY; // pad: where its middle is for this finger
    float x, y;             // pad: position, length up to PadReach
    unsigned keys;          // pad: keys held down
    bool tap;               // neither: touches the menu itself, x and y are where on the screen
};
std::map< SDL_FingerID, Finger > held;

// events that still wait for their turn; a move of the pad can press and release keys at once
std::deque< SDL_Event > pending;

float Aspect()
{
    return sr_screenHeight > 0 ? float( sr_screenWidth ) / sr_screenHeight : 1.0f;
}

float CentreX( Button const & b )
{
    return b.side < 0 ? b.x : Aspect() - b.x;
}

SDL_Event MakeKey( Uint32 timestamp, SDL_Scancode scancode, SDL_Keycode key, bool down )
{
    SDL_Event event;
    memset( &event, 0, sizeof( event ) );
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.timestamp = timestamp;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.scancode = scancode;
    event.key.keysym.sym = key;
    return event;
}

SDL_Event MakeTap( Uint32 timestamp, float x, float y, bool down )
{
    SDL_Event event;
    memset( &event, 0, sizeof( event ) );
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.timestamp = timestamp;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.button.x = int( x / Aspect() * sr_screenWidth );
    event.button.y = int( y * sr_screenHeight );
    return event;
}

void SetPadKeys( Finger & finger, unsigned keys, Uint32 timestamp )
{
    for ( int down = 0; down < 2; ++down ) // releases first
        for ( PadKey const & k : padKeys )
            if ( ( ( finger.keys ^ keys ) & k.bit ) && bool( keys & k.bit ) == bool( down ) )
                pending.push_back( MakeKey( timestamp, k.scancode, k.key, down ) );
    finger.keys = keys;
}

void MovePad( Finger & finger, float x, float y, Uint32 timestamp )
{
    finger.x = ( x - finger.originX ) / padR;
    finger.y = ( y - finger.originY ) / padR;
    // the middle follows a finger that goes further than it has to, so the way back is always
    // short: in a round, turns come fast after each other
    if ( !finger.menu )
    {
        // both ways on their own, or going up would pull the turns along
        float const side = PadReach( false );
        float const inX = fminf( side, fmaxf( -side, finger.x ) ), inY = fminf( padDownReach, fmaxf( -padUpReach, finger.y ) );
        if ( inX != finger.x )
            finger.originX = x - inX * padR;
        if ( inY != finger.y )
            finger.originY = y - inY * padR;
        finger.x = inX;
        finger.y = inY;
        SetPadKeys( finger, PadKeysAt( finger.x, finger.y, finger.keys, false ), timestamp );
        return;
    }
    float const reach = PadReach( finger.menu );
    float const length = sqrtf( finger.x * finger.x + finger.y * finger.y ) / reach;
    if ( length > 1 )
    {
        finger.x /= length;
        finger.y /= length;
        finger.originX = x - finger.x * padR;
        finger.originY = y - finger.y * padR;
    }
    SetPadKeys( finger, PadKeysAt( finger.x, finger.y, finger.keys, finger.menu ), timestamp );
}

bool HitsButton( Button const & b, float x, float y )
{
    x -= CentreX( b );
    y -= b.y;
    return x * x + y * y <= b.touch * b.touch;
}

void Release( std::map< SDL_FingerID, Finger >::iterator finger, Uint32 timestamp )
{
    if ( finger->second.tap )
        pending.push_back( MakeTap( timestamp, finger->second.x, finger->second.y, false ) );
    else if ( Button const * b = finger->second.button )
        pending.push_back( MakeKey( timestamp, b->scancode, b->key, false ) );
    else
        SetPadKeys( finger->second, 0, timestamp );
    held.erase( finger );
}

// translates a finger into key events, stored in pending
void HandleFinger( SDL_TouchFingerEvent const & e )
{
    float const x = e.x * Aspect(), y = e.y;
    auto const known = held.find( e.fingerId );

    switch ( e.type )
    {
    case SDL_FINGERDOWN:
    {
        if ( known != held.end() ) // its release got lost, for example while loading
            Release( known, e.timestamp );
        Layout const layout = CurrentLayout();
        for ( int i = 0; i < layout.count; ++i )
        {
            Button const & b = layout.buttons[i];
            if ( HitsButton( b, x, y ) )
            {
                held[ e.fingerId ] = { &b, false, 0, 0, 0, 0, 0, false };
                pending.push_back( MakeKey( e.timestamp, b.scancode, b.key, true ) );
                return;
            }
        }
        if ( Tapping() )
        {
            held[ e.fingerId ] = { nullptr, true, 0, 0, x, y, 0, true };
            pending.push_back( MakeTap( e.timestamp, x, y, true ) );
            return;
        }
        for ( auto const & finger : held )
            if ( !finger.second.button )
                return; // one thumb on the pad is enough
        if ( fabsf( x - padX ) <= padTouchX && fabsf( y - padY ) <= padTouchY )
        {
            // in a round, only the way of the thumb counts, not where it comes down
            bool const menu = uMenu::MenuActive();
            Finger & finger = held[ e.fingerId ] = { nullptr, menu, menu ? padX : x, menu ? padY : y, 0, 0, 0, false };
            MovePad( finger, x, y, e.timestamp );
        }
        return;
    }
    case SDL_FINGERMOTION:
        if ( known != held.end() && known->second.tap )
        {
            known->second.x = x;
            known->second.y = y;
        }
        else if ( known != held.end() && !known->second.button )
            MovePad( known->second, x, y, e.timestamp );
        return;
    case SDL_FINGERUP:
        if ( known != held.end() )
            Release( known, e.timestamp );
        return;
    }
}

// draws in the coordinates of the buttons: x in 0..aspect, y in 0..1 from the top
void Vertex( float x, float y )
{
    glVertex2f( x / Aspect() * 2 - 1, 1 - y * 2 );
}

// a disc, or a ring if inner > 0
void Disc( float x, float y, float r, float inner = 0 )
{
    int const segments = 40;
    BeginTriangles();
    for ( int i = 0; i < segments; ++i )
    {
        float const a = i * 2 * float( M_PI ) / segments, b = ( i + 1 ) * 2 * float( M_PI ) / segments;
        float const ca = cosf( a ), sa = sinf( a ), cb = cosf( b ), sb = sinf( b );
        Vertex( x + ca * r, y + sa * r );
        Vertex( x + cb * r, y + sb * r );
        Vertex( x + ca * inner, y + sa * inner );
        if ( inner > 0 )
        {
            Vertex( x + cb * r, y + sb * r );
            Vertex( x + cb * inner, y + sb * inner );
            Vertex( x + ca * inner, y + sa * inner );
        }
    }
    RenderEnd();
}

void Text( float x, float y, char const * text, float height )
{
    DisplayTextAutoWidth( x / Aspect() * 2 - 1, 1 - y * 2, text, height, 0 );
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

    float knobX = 0, knobY = 0;
    bool padPressed = false;
    for ( auto const & finger : held )
        if ( !finger.second.button && !finger.second.tap )
        {
            padPressed = true;
            knobX = finger.second.x / PadReach( finger.second.menu );
            knobY = finger.second.y / ( finger.second.menu ? 1 : padUpReach );
        }

    if ( !Tapping() )
    {
        glDisable( GL_TEXTURE_2D );
        glColor4f( .05f, .07f, .1f, su_touchAlpha );
        Disc( padX, padY, padR );
        glColor4f( .7f, .75f, .8f, su_touchAlpha );
        Disc( padX, padY, padR, padR * .95f );
        float const x = padX + knobX * ( padR - padKnob * .6f ), y = padY + knobY * ( padR - padKnob * .6f );
        glColor4f( .55f, .6f, .65f, padPressed ? .8f : su_touchAlpha + .1f );
        Disc( x, y, padKnob );
        glColor4f( .8f, .85f, .9f, padPressed ? .8f : su_touchAlpha + .1f );
        Disc( x, y, padKnob, padKnob * .85f );
    }

    Layout const layout = CurrentLayout();
    for ( int i = 0; i < layout.count; ++i )
    {
        Button const & b = layout.buttons[i];
        bool pressed = false;
        for ( auto const & finger : held )
            pressed |= finger.second.button == &b;

        float const x = CentreX( b ), alpha = pressed ? .9f : su_touchAlpha + .1f;
        glDisable( GL_TEXTURE_2D );
        glColor4f( b.red, b.green, b.blue, alpha );
        if ( b.r > 0 )
        {
            Disc( x, b.y, b.r );
            glColor4f( 1, 1, 1, alpha * .6f );
            Disc( x, b.y, b.r, b.r * .94f );
            glColor4f( 1, 1, 1, alpha + .2f );
            Text( x, b.y - .028f, b.letter, .17f );
            Text( x, b.y + .06f, b.label, .07f );
        }
        else
        {
            float const w = .09f, h = .055f;
            BeginQuads();
            Vertex( x - w, b.y - h );
            Vertex( x + w, b.y - h );
            Vertex( x + w, b.y + h );
            Vertex( x - w, b.y + h );
            RenderEnd();
            glColor4f( 1, 1, 1, alpha + .2f );
            Text( x, b.y, b.label, .075f );
        }
    }
    glColor4f( 1, 1, 1, 1 );
}

rPerFrameTask touchTask( &RenderTouch );
}

void su_TouchPower( char const * label, float red, float green, float blue )
{
    Button & b = gameButtons[1];
    b.label = label;
    b.red = red;
    b.green = green;
    b.blue = blue;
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
    case SDL_FINGERUP:
    case SDL_FINGERMOTION:
        HandleFinger( event.tfinger );
        return su_TouchPending( event );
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

bool su_TouchPending( SDL_Event & event )
{
    if ( pending.empty() )
        return false;
    event = pending.front();
    pending.pop_front();
    return true;
}

tString su_TouchKeyName( int scancode )
{
    for ( PadKey const & k : padKeys )
        if ( k.scancode == scancode && ( k.bit & ( PAD_LEFT | PAD_RIGHT ) ) ) // the others are for menus
            return tString( tOutput( k.name ) );
    for ( Button const & b : gameButtons )
        if ( b.scancode == scancode )
            return tString( b.letter[0] ? b.letter : b.label );
    return tString();
}

bool su_TouchTaps( bool on )
{
    su_taps = on;
    return su_TouchMode() == 4;
}

void su_TouchFreeWidth( float & left, float & right )
{
    if ( su_TouchMode() != 4 )
        return;
    left  = ( padX + padR + .04f ) / Aspect() * 2 - 1;
    right = 1 - ( menuButtons[1].x + menuButtons[1].r + .04f ) / Aspect() * 2;
}

#endif
#endif
