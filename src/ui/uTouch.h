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

#ifndef DEDICATED
#if SDL_VERSION_ATLEAST(2,0,0)

//! turns finger events on the on-screen buttons into key events, so menus and
//! key bindings work as they are. Returns false if the event is to be dropped.
bool su_TouchTranslate( SDL_Event & event );

#endif
#endif

#endif
