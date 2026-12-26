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

#ifndef ArmageTron_SEEDRANDOM_H
#define ArmageTron_SEEDRANDOM_H

// small deterministic random generator (xorshift), the same on every computer
class gSeedRandom
{
public:
    explicit gSeedRandom( unsigned int seed ): state_( seed ? seed : 0x9e3779b9u )
    {
        for ( int i = 0; i < 4; ++i )
        {
            Next();
        }
    }

    unsigned int Next()
    {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }

    //! integer in [low, high]
    int Range( int low, int high )
    {
        return high > low ? low + static_cast< int >( Next() % static_cast< unsigned int >( high - low + 1 ) ) : low;
    }

    //! true with the given chance in percent
    bool Chance( int percent )
    {
        return Range( 0, 99 ) < percent;
    }

private:
    unsigned int state_;
};

#endif
