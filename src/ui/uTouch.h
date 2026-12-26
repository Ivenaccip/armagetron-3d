/*
3D fork, Android: on-screen touch controls (ENABLE_TOUCH 4).

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.
*/

#ifndef ArmageTron_TOUCH_H
#define ArmageTron_TOUCH_H

#include "rSDL.h"
#include "tString.h"
#include "defs.h"

#ifndef DEDICATED
#if SDL_VERSION_ATLEAST(2,0,0)

//! turns finger events on the circle pad and the buttons into key events, so menus and
//! key bindings work as they are. Returns false if the event is to be dropped.
bool su_TouchTranslate( SDL_Event & event );

//! fetches the next of the key events that are left over from the last finger event
bool su_TouchPending( SDL_Event & event );

//! what to call a key in help texts; empty if there is no control on the screen for it
tString su_TouchKeyName( int scancode );

//! what the B button does in a round: the name on it and its color
void su_TouchPower( char const * label, float red, float green, float blue );

//! how far the thumb has to move to turn (TOUCH_TURN_DISTANCE), for the menu
REAL & su_TouchTurn();

//! menu screens where things are touched directly (their taps arrive as mouse buttons):
//! no circle pad and no A button, only a small one to go back. True if there is a touch screen
bool su_TouchTaps( bool on );

//! narrows a range of x coordinates at the bottom of a menu to what the controls leave free
void su_TouchFreeWidth( float & left, float & right );

#endif
#endif

#endif
