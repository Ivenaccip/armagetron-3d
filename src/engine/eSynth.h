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

#ifndef ArmageTron_SYNTH_H
#define ArmageTron_SYNTH_H

// 3D fork: a small synthesizer and step sequencer for the music of the rounds.
//
// Nothing comes from a recording. The song is a list of notes (eSynthSong) and
// every instrument is computed sample by sample from oscillators, noise,
// filters and envelopes. This file does not depend on the rest of the game, so
// it also builds on its own: batch/fork3d/sintetizador_wav.cpp renders the
// same music to a WAV file (that is what the Colab notebook uses).
//
// Threads: the game calls Play, Stop and the Set functions; the audio thread
// calls Render. They only share atomic values.

#include <atomic>
#include <memory>
#include <string>
#include <vector>

//! one note of a song; times are counted in sixteenth notes
struct eSynthEvent
{
    //! Lead is the melody: up to two notes (the second usually an octave), with an echo.
    //! A Lead note whose length reaches the next one is tied to it and glides.
    //! Filter moves the song's own filter from where it is to velocity (0 closed, 1 open)
    //! over length sixteenths; length 0 jumps there. It does not touch the drums.
    //! Riser is noise that climbs in pitch and volume over length sixteenths, the whoosh
    //! before a new section. Crash is a cymbal.
    enum Track { Kick, Clap, HatClosed, HatOpen, Bass, Chord, Arp, Lead, Filter, Riser, Crash };

    int   step = 0;                 //!< when it starts, in sixteenths from the start of the song
    int   track = Kick;             //!< which instrument plays it
    int   length = 1;               //!< how long it is held, in sixteenths
    float velocity = 1;             //!< how hard it is played (0..1)
    int   count = 0;                //!< how many notes (a chord has several, drums none)
    int   notes[4] = { 0, 0, 0, 0 }; //!< MIDI note numbers (69 is the A at 440 Hz)
};

//! a song: its notes and where it loops
struct eSynthSong
{
    float bpm = 124;                   //!< tempo in beats (quarter notes) per minute
    float swing = 0;                   //!< how late the off sixteenths come, as a share of a sixteenth: 0 straight, .1 is like 55% swing on a drum machine (up to .4)
    int   steps = 0;                   //!< length in sixteenths
    int   loopStart = 0;               //!< at the end, play goes on from here; what comes before plays once
    std::vector< eSynthEvent > events; //!< the notes, in any order

    //! the built-in French house loop: four bars of intro, then sixteen that repeat
    static eSynthSong Default();

    //! reads a song in the text format of batch/fork3d/sintetizador_wav.cpp (the one the
    //! Colab composer writes). Lines it does not understand are skipped and described in
    //! 'problems', if given. Returns false, leaving the song as it was, if there is no note at all
    bool FromText( std::string const & text, std::string * problems = nullptr );

    //! the song in that text format
    std::string ToText() const;
};

class eSynth
{
public:
    eSynth();
    ~eSynth();

    //! replaces the song. Only while the audio thread is not rendering (before audio starts, or in a tool)
    void SetSong( eSynthSong const & song );

    //! hands over a song from any thread, also while the music plays. It starts the next time
    //! the music starts over: call Play to switch to it right away
    void QueueSong( eSynthSong const & song );

    //! sets the sample rate; call it from the thread that renders. Cheap if the rate does not change
    void SetSampleRate( int rate );

    // control, from any thread
    void Play();                         //!< starts the song from the beginning, fading in
    void Stop();                         //!< fades out
    void SetVolume( float volume );      //!< 0..1.5
    void SetIntensity( float intensity ); //!< 0..1: the filters open, the arpeggio comes in from about .35
    void SetAirborne( bool airborne );   //!< drops the kick, the clap and the bass, and thins out the rest, like a break
    void SetInverted( bool inverted );   //!< muffles everything, as if heard from under water

    bool Playing() const { return playing_; }

    //! computes the next frames samples into left and right, overwriting them.
    //! Returns false when silent (stopped and faded out); the buffers are zero then.
    bool Render( float * left, float * right, int frames );

private:
    std::atomic< bool >  playing_{ false };
    std::atomic< int >   starts_{ 0 };      //!< counts Play calls; the audio thread restarts the song when it changes
    std::atomic< float > volume_{ .7f };
    std::atomic< float > intensity_{ 0 };
    std::atomic< bool >  airborne_{ false };
    std::atomic< bool >  inverted_{ false };
    std::atomic< eSynthSong * > queued_{ nullptr }; //!< a song from QueueSong the audio thread has not taken yet

    struct State;
    std::unique_ptr< State > state_; //!< everything the audio thread works with
};

#endif
