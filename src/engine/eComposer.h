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

#ifndef ArmageTron_COMPOSER_H
#define ArmageTron_COMPOSER_H

// 3D fork: composes the music of a match for the synthesizer (eSynth.h).
//
// It is version 2 of batch/fork3d/compositor.py, the composer of the Colab notebook,
// in C++. A Markov chain picks the chords with the chord changes of a style profile;
// rules write a melody, voice the chords and arrange the song with an energy curve;
// a critic scores several candidate songs and keeps the best one. The Python file
// explains every rule at length.
//
// Only the standard library is used, so batch/fork3d/sintetizador_wav.cpp builds it
// outside the game too. The random numbers are not numpy's, so a seed gives another
// song here than in Colab; to play a song from Colab, load its text (MUSIC_SONG_3D).

#include "eSynth.h"

#include <string>

//! a style profile: how often each chord change happened in reference songs
//! (see batch/fork3d/huella.py). The built-in one is eComposerProfile.cpp, written by
//! batch/fork3d/perfil_a_cpp.py
struct eComposerProfile
{
    struct Change
    {
        char const * from;  //!< a chord as a degree of the key: "i", "bVImaj7", "iv7"...
        char const * to;
        int          count; //!< how many times it happened
    };

    Change const *       changes = nullptr;
    int                  changeCount = 0;
    int                  bars[3] = { 0, 0, 0 }; //!< how many times a chord lasted one, two and four bars
    char const * const * mostUsed = nullptr;    //!< chords from the most used down
    int                  mostUsedCount = 0;
    float const *        tempos = nullptr;      //!< tempos of the reference songs with a clear beat
    int                  tempoCount = 0;

    static eComposerProfile const & Builtin();
};

//! what can be chosen; the defaults are those of the Colab notebook
struct eComposerOptions
{
    int   key = -1;         //!< tonic from 0 (C) to 11 (B); -1: the seed chooses
    float bpm = 0;          //!< 0: from the profile (about 120)
    float swing = -1;       //!< how late the off sixteenths come (see eSynthSong); -1: the seed chooses
    float adventure = 1;    //!< above 1 more surprising chord changes, below 1 more typical ones
    float cinema = 1;       //!< how much the chain prefers chord changes that move a single note (P, L, R)
    int   candidates = 24;  //!< songs the critic compares
    bool  minorOnly = true; //!< leaves out the major chord on the tonic
};

struct eComposition
{
    eSynthSong  song;
    std::string summary; //!< one line: key, tempo, chords and the critic's score
    float       score = 0;
};

//! composes a song. The same seed, options and profile always give the same song
eComposition eCompose( unsigned int seed, eComposerOptions const & options = eComposerOptions(),
                       eComposerProfile const & profile = eComposerProfile::Builtin() );

#endif
