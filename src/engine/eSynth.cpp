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

// 3D fork: synthesizer and step sequencer, see eSynth.h.
// Only the standard library is used here, so the file builds outside the game.

#include "eSynth.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
const float synthPi = 3.14159265358979f;

//! samples between two updates of filters and smoothed controls
const int synthControlBlock = 32;

float synthMidiToHz( int note )
{
    return 440.f * std::pow( 2.f, ( note - 69 ) / 12.f );
}

//! factor that makes something decay with the given time constant, applied once per sample
float synthDecay( float seconds, float rate )
{
    return std::exp( -1.f / ( seconds * rate ) );
}

//! share of the way to a target covered per sample (or per control block of the given samples)
float synthApproach( float seconds, float rate, float samples = 1 )
{
    return 1.f - std::exp( -samples / ( seconds * rate ) );
}

float synthClamp( float x, float low, float high )
{
    return x < low ? low : ( x > high ? high : x );
}

//! gentle saturation: almost linear for small values, never above 1
float synthSoftClip( float x )
{
    if ( x > 3 )
    {
        return 1;
    }
    if ( x < -3 )
    {
        return -1;
    }
    float x2 = x * x;
    return x * ( 27 + x2 ) / ( 27 + 9 * x2 );
}

//! correction around the jump of a saw or square wave, so it does not alias (polyBLEP)
float synthBlep( float t, float dt )
{
    if ( t < dt )
    {
        t /= dt;
        return t + t - t * t - 1;
    }
    if ( t > 1 - dt )
    {
        t = ( t - 1 ) / dt;
        return t * t + t + t + 1;
    }
    return 0;
}

//! saw wave from -1 to 1
struct SynthSaw
{
    float phase = 0, inc = 0;

    void SetFrequency( float hz, float rate )
    {
        inc = synthClamp( hz / rate, 0, .45f );
    }

    float Next()
    {
        float value = 2 * phase - 1 - synthBlep( phase, inc );
        phase += inc;
        if ( phase >= 1 )
        {
            phase -= 1;
        }
        return value;
    }
};

//! square wave from -1 to 1
struct SynthSquare
{
    float phase = 0, inc = 0;

    void SetFrequency( float hz, float rate )
    {
        inc = synthClamp( hz / rate, 0, .45f );
    }

    float Next()
    {
        float value = phase < .5f ? 1.f : -1.f;
        value += synthBlep( phase, inc );
        float half = phase + .5f;
        if ( half >= 1 )
        {
            half -= 1;
        }
        value -= synthBlep( half, inc );
        phase += inc;
        if ( phase >= 1 )
        {
            phase -= 1;
        }
        return value;
    }
};

//! resonant filter with low, band and high pass outputs (state variable filter, trapezoidal)
struct SynthFilter
{
    float a1 = 0, a2 = 0, a3 = 0, k = 1.4142f;
    float ic1 = 0, ic2 = 0;

    void Set( float cutoff, float q, float rate )
    {
        cutoff = synthClamp( cutoff, 20, .45f * rate );
        float g = std::tan( synthPi * cutoff / rate );
        k = 1 / q;
        a1 = 1 / ( 1 + g * ( g + k ) );
        a2 = g * a1;
        a3 = g * a2;
    }

    void SetLike( SynthFilter const & other )
    {
        a1 = other.a1;
        a2 = other.a2;
        a3 = other.a3;
        k = other.k;
    }

    void Process( float in, float & low, float & band, float & high )
    {
        float v3 = in - ic2;
        float v1 = a1 * ic1 + a2 * v3;
        float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1;
        ic2 = 2 * v2 - ic2;
        low = v2;
        band = v1;
        high = in - k * v1 - v2;
    }

    float Low( float in )
    {
        float low, band, high;
        Process( in, low, band, high );
        return low;
    }

    float Band( float in )
    {
        float low, band, high;
        Process( in, low, band, high );
        return band;
    }

    float High( float in )
    {
        float low, band, high;
        Process( in, low, band, high );
        return high;
    }

    //! keeps tiny leftovers from turning into denormal numbers, which are very slow on older processors
    void Flush()
    {
        if ( std::fabs( ic1 ) < 1E-15f )
        {
            ic1 = 0;
        }
        if ( std::fabs( ic2 ) < 1E-15f )
        {
            ic2 = 0;
        }
    }

    void Reset()
    {
        ic1 = ic2 = 0;
    }
};

//! attack while held, then a slow fall to a sustain level, and a release when let go
struct SynthEnvelope
{
    float level = 0;
    bool  held = false, attacking = false;
    int   heldLeft = 0;
    float attack = 0, decay = 0, sustain = 1, release = 0; // per sample

    void Configure( float attackSeconds, float decaySeconds, float sustainLevel, float releaseSeconds, float rate )
    {
        attack = synthApproach( attackSeconds, rate );
        decay = synthApproach( decaySeconds, rate );
        sustain = sustainLevel;
        release = synthDecay( releaseSeconds, rate );
    }

    void Start( int samples )
    {
        held = true;
        attacking = true;
        heldLeft = samples;
    }

    bool Active() const
    {
        return held || level > 1E-4f;
    }

    float Next()
    {
        if ( held )
        {
            if ( attacking )
            {
                level += ( 1.05f - level ) * attack;
                if ( level >= 1 )
                {
                    level = 1;
                    attacking = false;
                }
            }
            else
            {
                level += ( sustain - level ) * decay;
            }
            if ( --heldLeft <= 0 )
            {
                held = false;
            }
        }
        else
        {
            level *= release;
            if ( level < 1E-4f )
            {
                level = 0;
            }
        }
        return level;
    }
};

//! kick drum: a sine wave that drops in pitch very fast
struct SynthKick
{
    bool  on = false;
    float phase = 0, amp = 0, pitch = 0, velocity = 0;
    float ampDecay = 0, pitchDecay = 0;

    void Trigger( float v )
    {
        on = true;
        phase = 0;
        amp = 1;
        pitch = 1;
        velocity = v;
    }

    float Next( float rate )
    {
        if ( !on )
        {
            return 0;
        }
        float hz = 46 + 120 * pitch;
        phase += hz / rate;
        if ( phase >= 1 )
        {
            phase -= 1;
        }
        float out = std::sin( 2 * synthPi * phase ) * amp * velocity;
        amp *= ampDecay;
        pitch *= pitchDecay;
        if ( amp < 1E-4f )
        {
            on = false;
        }
        return out;
    }
};

//! hand clap: three quick bursts of noise and a short tail, through a band pass
struct SynthClap
{
    bool  on = false;
    float time = 0, velocity = 0;
    SynthFilter filter;

    void Trigger( float v )
    {
        on = true;
        time = 0;
        velocity = v;
    }

    float Next( float noise, float rate )
    {
        if ( !on )
        {
            return 0;
        }
        static const float bursts[3] = { 0, .011f, .023f };
        float env = 0;
        for ( float start: bursts )
        {
            if ( time >= start )
            {
                env = std::max( env, std::exp( -( time - start ) / .0045f ) );
            }
        }
        if ( time >= bursts[2] )
        {
            env = std::max( env, .55f * std::exp( -( time - bursts[2] ) / .09f ) );
        }
        time += 1 / rate;
        if ( time > .6f )
        {
            on = false;
        }
        return filter.Band( noise ) * env * velocity * 1.6f;
    }
};

//! hi-hat: high passed noise; an open one rings longer. A new one cuts the old one off
struct SynthHat
{
    bool  on = false;
    float amp = 0, decay = 0, velocity = 0;
    float closedDecay = 0, openDecay = 0;
    SynthFilter filter;

    void Trigger( float v, bool open )
    {
        on = true;
        amp = 1;
        velocity = v;
        decay = open ? openDecay : closedDecay;
    }

    float Next( float noise )
    {
        if ( !on )
        {
            return 0;
        }
        float out = filter.High( noise ) * amp * velocity;
        amp *= decay;
        if ( amp < 1E-4f )
        {
            on = false;
        }
        return out;
    }
};

//! bass: a saw wave and a sine for weight, through a resonant low pass that closes after each note
struct SynthBass
{
    SynthSaw      saw;
    float         subPhase = 0, subInc = 0;
    SynthEnvelope env;
    float         filterEnv = 0, filterDecay = 0, velocity = 0;
    SynthFilter   filter;

    void Trigger( int note, int samples, float v, float rate )
    {
        float hz = synthMidiToHz( note );
        saw.SetFrequency( hz, rate );
        subInc = hz / rate;
        env.Start( samples );
        filterEnv = 1;
        velocity = v;
    }

    float Next()
    {
        if ( !env.Active() )
        {
            return 0;
        }
        float amp = env.Next();
        filterEnv *= filterDecay;
        subPhase += subInc;
        if ( subPhase >= 1 )
        {
            subPhase -= 1;
        }
        float raw = saw.Next() * .7f + std::sin( 2 * synthPi * subPhase ) * .5f;
        return filter.Low( raw ) * amp * velocity;
    }
};

//! chord stabs: two slightly detuned saws per note, one heard on each side, through a low pass
struct SynthChord
{
    SynthSaw      saws[8];
    int           count = 0;
    SynthEnvelope env;
    float         filterEnv = 0, filterDecay = 0, velocity = 0;
    SynthFilter   filterLeft, filterRight;

    SynthChord()
    {
        // start the saws at different points so they don't buzz in step
        for ( int i = 0; i < 8; ++i )
        {
            saws[i].phase = .137f * i - std::floor( .137f * i );
        }
    }

    void Trigger( int const * notes, int n, int samples, float v, float rate )
    {
        static const float detuneUp = 1.004631f;   // 8 cents
        static const float detuneDown = .995392f;
        count = std::min( n, 4 );
        for ( int i = 0; i < count; ++i )
        {
            float hz = synthMidiToHz( notes[i] );
            saws[2 * i].SetFrequency( hz * detuneUp, rate );
            saws[2 * i + 1].SetFrequency( hz * detuneDown, rate );
        }
        env.Start( samples );
        filterEnv = 1;
        velocity = v;
    }

    void Next( float & left, float & right )
    {
        if ( count == 0 || !env.Active() )
        {
            left = right = 0;
            return;
        }
        float amp = env.Next() * velocity / count;
        filterEnv *= filterDecay;
        float l = 0, r = 0;
        for ( int i = 0; i < count; ++i )
        {
            l += saws[2 * i].Next();
            r += saws[2 * i + 1].Next();
        }
        left = filterLeft.Low( l ) * amp;
        right = filterRight.Low( r ) * amp;
    }
};

//! arpeggio: a short square wave note, every other one more to the left or to the right
struct SynthArp
{
    bool        on = false;
    SynthSquare square;
    float       amp = 0, decay = 0, velocity = 0, pan = .5f;
    SynthFilter filter;

    void Trigger( int note, float v, float rate )
    {
        square.SetFrequency( synthMidiToHz( note ), rate );
        on = true;
        amp = 1;
        velocity = v;
        pan = -pan;
    }

    float Next()
    {
        if ( !on )
        {
            return 0;
        }
        float out = filter.Low( square.Next() ) * amp * velocity;
        amp *= decay;
        if ( amp < 1E-4f )
        {
            on = false;
        }
        return out;
    }
};
}

// everything the audio thread works with
struct eSynth::State
{
    float rate = 0;
    int   rateInt = 0;

    eSynthSong         song;
    std::vector< int > firstEvent; //!< index of the first event of each step (sorted events)

    // sequencer
    bool   running = false;       //!< producing sound (playing, or fading out)
    bool   restartPending = false;
    int    startsSeen = 0;
    int    step = -1;
    double stepPos = 0;           //!< samples since the current step began
    double samplesPerStep = 1;
    int    controlLeft = 0;

    // smoothed controls
    float gain = 0, intensity = 0, air = 0, inverted = 0, arpGain = 0;
    float gainApproach = 0, gainApproachFast = 0, intensityApproach = 0, airApproach = 0, invertedApproach = 0;

    // sidechain: everything ducks a little on every kick, which makes the music pump
    float duckSlow = 0, duckFast = 0, duckSlowDecay = 0, duckFastDecay = 0;

    std::uint32_t noise = 0x2545F491u;

    SynthKick  kick;
    SynthClap  clap;
    SynthHat   hat;
    SynthBass  bass;
    SynthChord chord;
    SynthArp   arp;

    SynthFilter airLeft, airRight;           //!< high pass on chords and arpeggio while airborne
    SynthFilter invertedLeft, invertedRight; //!< low pass on everything while upside down

    float Noise()
    {
        noise ^= noise << 13;
        noise ^= noise >> 17;
        noise ^= noise << 5;
        return static_cast< std::int32_t >( noise ) * ( 1.f / 2147483648.f );
    }

    void SetRate( int r )
    {
        rateInt = r;
        rate = static_cast< float >( r );

        kick.ampDecay = synthDecay( .13f, rate );
        kick.pitchDecay = synthDecay( .028f, rate );
        clap.filter.Set( 1300, .9f, rate );
        hat.filter.Set( 7000, .7f, rate );
        hat.closedDecay = synthDecay( .022f, rate );
        hat.openDecay = synthDecay( .085f, rate );
        bass.env.Configure( .002f, .25f, .75f, .03f, rate );
        bass.filterDecay = synthDecay( .085f, rate );
        chord.env.Configure( .004f, .18f, .55f, .07f, rate );
        chord.filterDecay = synthDecay( .12f, rate );
        arp.decay = synthDecay( .08f, rate );
        arp.filter.Set( 2600, .8f, rate );

        duckSlowDecay = synthDecay( .1f, rate );
        duckFastDecay = synthDecay( .004f, rate );

        gainApproach = synthApproach( .35f, rate, synthControlBlock );
        gainApproachFast = synthApproach( .03f, rate, synthControlBlock );
        intensityApproach = synthApproach( .25f, rate, synthControlBlock );
        airApproach = synthApproach( .04f, rate, synthControlBlock );
        invertedApproach = synthApproach( .25f, rate, synthControlBlock );

        UpdateTempo();
        UpdateFilters();
    }

    void UpdateTempo()
    {
        float bpm = song.bpm > 20 ? song.bpm : 120;
        samplesPerStep = rate * 60.0 / bpm / 4.0;
        if ( samplesPerStep < 1 )
        {
            samplesPerStep = 1;
        }
    }

    void SetSong( eSynthSong const & newSong )
    {
        song = newSong;
        std::stable_sort( song.events.begin(), song.events.end(),
                          []( eSynthEvent const & a, eSynthEvent const & b ) { return a.step < b.step; } );
        if ( song.steps < 1 )
        {
            song.steps = 1;
        }
        if ( song.loopStart < 0 || song.loopStart >= song.steps )
        {
            song.loopStart = 0;
        }
        firstEvent.assign( song.steps + 1, static_cast< int >( song.events.size() ) );
        for ( int i = static_cast< int >( song.events.size() ) - 1; i >= 0; --i )
        {
            int s = song.events[i].step;
            if ( s >= 0 && s < song.steps )
            {
                firstEvent[s] = i;
            }
        }
        // steps without events point at the next step that has one
        for ( int s = song.steps - 1; s >= 0; --s )
        {
            firstEvent[s] = std::min( firstEvent[s], firstEvent[s + 1] );
        }
        UpdateTempo();
        Restart();
    }

    //! back to the start of the song, all voices quiet
    void Restart()
    {
        step = -1;
        stepPos = samplesPerStep; // the first sample starts step 0
        kick.on = false;
        clap.on = false;
        hat.on = false;
        bass.env.held = bass.env.attacking = false;
        bass.env.level = 0;
        chord.env.held = chord.env.attacking = false;
        chord.env.level = 0;
        arp.on = false;
        duckSlow = duckFast = 0;
        running = true;
        restartPending = false;
    }

    void NextStep()
    {
        if ( ++step >= song.steps )
        {
            step = song.loopStart;
        }
        int end = firstEvent[step + 1];
        for ( int i = firstEvent[step]; i < end; ++i )
        {
            if ( song.events[i].step == step )
            {
                Trigger( song.events[i] );
            }
        }
    }

    void Trigger( eSynthEvent const & e )
    {
        int held = static_cast< int >( e.length * samplesPerStep * .85 );
        if ( held < 1 )
        {
            held = 1;
        }
        float v = synthClamp( e.velocity, 0, 1 );
        switch ( e.track )
        {
        case eSynthEvent::Kick:
            kick.Trigger( v );
            duckSlow = duckFast = 1;
            break;
        case eSynthEvent::Clap:
            clap.Trigger( v );
            break;
        case eSynthEvent::HatClosed:
            hat.Trigger( v, false );
            break;
        case eSynthEvent::HatOpen:
            hat.Trigger( v, true );
            break;
        case eSynthEvent::Bass:
            if ( e.count > 0 )
            {
                bass.Trigger( e.notes[0], held, v, rate );
            }
            break;
        case eSynthEvent::Chord:
            if ( e.count > 0 )
            {
                chord.Trigger( e.notes, e.count, held, v, rate );
            }
            break;
        case eSynthEvent::Arp:
            if ( e.count > 0 )
            {
                arp.Trigger( e.notes[0], v, rate );
            }
            break;
        default:
            break;
        }
    }

    //! filter settings that follow the controls and the envelopes
    void UpdateFilters()
    {
        if ( rate <= 0 )
        {
            return;
        }
        // brightness: a bit dark at normal speed, wide open at full intensity
        float bright = .3f + .7f * intensity;

        float bassCutoff = 110.f * std::pow( 2.f, 2.8f * bright + 2.6f * bass.filterEnv );
        bass.filter.Set( bassCutoff, 1.6f, rate );

        float chordCutoff = 350.f * std::pow( 2.f, 4.f * bright + 1.2f * chord.filterEnv );
        chord.filterLeft.Set( chordCutoff, 1.1f, rate );
        chord.filterRight.SetLike( chord.filterLeft );

        // in the air the lows go away: high pass from 25 Hz up to 900 Hz
        float airCutoff = 25.f * std::pow( 36.f, air );
        airLeft.Set( airCutoff, .7071f, rate );
        airRight.SetLike( airLeft );

        // upside down: low pass from the top of the range down to 380 Hz
        float top = .45f * rate;
        float invertedCutoff = top * std::pow( 380.f / top, inverted );
        invertedLeft.Set( invertedCutoff, .9f, rate );
        invertedRight.SetLike( invertedLeft );

        SynthFilter * filters[] = { &clap.filter, &hat.filter, &bass.filter, &chord.filterLeft, &chord.filterRight,
                                    &arp.filter, &airLeft, &airRight, &invertedLeft, &invertedRight };
        for ( SynthFilter * f: filters )
        {
            f->Flush();
        }
    }

    //! once per control block: follow the controls set by the game
    void Control( bool playing, float volume, float targetIntensity, bool airborne, bool upsideDown )
    {
        float target = ( playing && !restartPending ) ? volume : 0;
        gain += ( target - gain ) * ( restartPending ? gainApproachFast : gainApproach );
        intensity += ( targetIntensity - intensity ) * intensityApproach;
        air += ( ( airborne ? 1.f : 0.f ) - air ) * airApproach;
        inverted += ( ( upsideDown ? 1.f : 0.f ) - inverted ) * invertedApproach;
        arpGain = synthClamp( ( intensity - .35f ) / .4f, 0, 1 );

        if ( restartPending && gain < 1E-3f )
        {
            Restart();
        }
        else if ( !playing && gain < 1E-4f )
        {
            running = false;
        }

        UpdateFilters();
    }
};

eSynth::eSynth()
    : state_( new State )
{
    state_->SetRate( 22050 );
    state_->SetSong( eSynthSong::Default() );
    state_->running = false;
}

eSynth::~eSynth()
{
}

void eSynth::SetSong( eSynthSong const & song )
{
    bool wasRunning = state_->running;
    state_->SetSong( song );
    state_->running = wasRunning;
}

void eSynth::SetSampleRate( int rate )
{
    if ( rate > 0 && rate != state_->rateInt )
    {
        state_->SetRate( rate );
    }
}

void eSynth::Play()
{
    ++starts_;
    playing_ = true;
}

void eSynth::Stop()
{
    playing_ = false;
}

void eSynth::SetVolume( float volume )
{
    volume_ = synthClamp( volume, 0, 1.5f );
}

void eSynth::SetIntensity( float intensity )
{
    intensity_ = synthClamp( intensity, 0, 1 );
}

void eSynth::SetAirborne( bool airborne )
{
    airborne_ = airborne;
}

void eSynth::SetInverted( bool inverted )
{
    inverted_ = inverted;
}

bool eSynth::Render( float * left, float * right, int frames )
{
    State & s = *state_;

    int starts = starts_.load();
    if ( starts != s.startsSeen )
    {
        s.startsSeen = starts;
        if ( s.running )
        {
            s.restartPending = true; // fade out quickly, then start over
        }
        else
        {
            s.Restart();
        }
    }

    if ( !s.running )
    {
        std::fill( left, left + frames, 0.f );
        std::fill( right, right + frames, 0.f );
        return false;
    }

    bool  playing = playing_.load();
    float volume = volume_.load();
    float intensity = intensity_.load();
    bool  airborne = airborne_.load();
    bool  inverted = inverted_.load();

    for ( int i = 0; i < frames; ++i )
    {
        if ( --s.controlLeft <= 0 )
        {
            s.controlLeft = synthControlBlock;
            s.Control( playing, volume, intensity, airborne, inverted );
            if ( !s.running )
            {
                std::fill( left + i, left + frames, 0.f );
                std::fill( right + i, right + frames, 0.f );
                return i > 0;
            }
        }

        // sequencer
        if ( s.stepPos >= s.samplesPerStep )
        {
            s.stepPos -= s.samplesPerStep;
            s.NextStep();
        }
        s.stepPos += 1;

        float noise = s.Noise();
        float kick = s.kick.Next( s.rate );
        float clap = s.clap.Next( noise, s.rate );
        float hat = s.hat.Next( noise );
        float bass = s.bass.Next();
        float chordLeft, chordRight;
        s.chord.Next( chordLeft, chordRight );
        float arp = s.arp.Next() * s.arpGain;

        // the pump: a fast dip after each kick that comes back over a tenth of a second
        s.duckSlow *= s.duckSlowDecay;
        s.duckFast *= s.duckFastDecay;
        float duck = ( s.duckSlow - s.duckFast ) * 1.18f;
        float duckChords = 1 - .6f * duck;
        float duckBass = 1 - .4f * duck;

        // kick, clap and bass go quiet in the air
        float rhythm = 1 - s.air;
        float center = ( kick * .8f + clap * .3f + bass * .42f * duckBass ) * rhythm + hat * .16f;

        float arpLeft = arp * ( s.arp.pan < 0 ? 1 : 1 - s.arp.pan );
        float arpRight = arp * ( s.arp.pan > 0 ? 1 : 1 + s.arp.pan );
        float busLeft = ( chordLeft * .3f + arpLeft * .14f ) * duckChords;
        float busRight = ( chordRight * .3f + arpRight * .14f ) * duckChords;
        busLeft = s.airLeft.High( busLeft );
        busRight = s.airRight.High( busRight );

        float outLeft = s.invertedLeft.Low( center + busLeft );
        float outRight = s.invertedRight.Low( center + busRight );

        left[i] = synthSoftClip( outLeft * s.gain );
        right[i] = synthSoftClip( outRight * s.gain );
    }

    return true;
}

// *******************************************************************************************
// *
// *	the built-in song
// *
// *******************************************************************************************

namespace
{
eSynthEvent synthNote( int step, int track, int length, float velocity, int note = -1 )
{
    eSynthEvent e;
    e.step = step;
    e.track = track;
    e.length = length;
    e.velocity = velocity;
    if ( note >= 0 )
    {
        e.count = 1;
        e.notes[0] = note;
    }
    return e;
}
}

// A French house loop in A minor, 124 beats per minute. Four bars of intro
// (filtered chords and hats, the kick joins in the third bar), then sixteen bars
// that repeat: two times the chords Am7, Dm7, Fmaj7 and Em7, two bars each, with
// a second bass line in the second half and a clap roll at the end of each half.
eSynthSong eSynthSong::Default()
{
    eSynthSong song;
    song.bpm = 124;

    int const introBars = 4;
    int const loopBars = 16;
    song.steps = ( introBars + loopBars ) * 16;
    song.loopStart = introBars * 16;

    // chord notes (voiced close together) and the bass root of each chord
    static const int chords[4][4] = { { 57, 60, 64, 67 },    // Am7
                                      { 57, 60, 62, 65 },    // Dm7
                                      { 53, 57, 60, 64 },    // Fmaj7
                                      { 55, 59, 62, 64 } };  // Em7
    static const int roots[4] = { 45, 38, 41, 40 };          // A2, D2, F2, E2

    // step in the bar, semitones above the root, length, velocity
    struct Hit
    {
        int step, interval, length;
        float velocity;
    };
    static const Hit bassA[] = { { 2, 0, 2, 1 }, { 6, 0, 1, .85f }, { 7, 12, 1, .7f },
                                 { 10, 0, 2, 1 }, { 13, 7, 1, .65f }, { 14, 12, 2, .85f } };
    static const Hit bassB[] = { { 2, 0, 2, 1 }, { 4, 12, 1, .6f }, { 6, 0, 2, .9f }, { 9, 7, 1, .7f },
                                 { 10, 0, 2, 1 }, { 14, 12, 1, .85f }, { 15, 7, 1, .6f } };
    static const Hit stabs[] = { { 0, 0, 3, 1 }, { 3, 0, 2, .8f }, { 6, 0, 3, .9f }, { 10, 0, 2, .8f }, { 12, 0, 3, .95f } };

    // which chord note the arpeggio plays on each sixteenth (an octave up)
    static const int arpOrder[8] = { 0, 2, 1, 3, 0, 2, 3, 1 };

    for ( int bar = 0; bar < introBars + loopBars; ++bar )
    {
        bool intro = bar < introBars;
        int  inLoop = intro ? bar : bar - introBars;
        int  chord = ( inLoop / 2 ) % 4;
        bool fill = !intro && inLoop % 8 == 7;
        int  base = bar * 16;

        // kick on every beat; in the last bar of each half it leaves room for the clap roll
        if ( !intro || bar >= 2 )
        {
            for ( int beat = 0; beat < 4; ++beat )
            {
                if ( !( fill && beat == 3 ) )
                {
                    song.events.push_back( synthNote( base + beat * 4, eSynthEvent::Kick, 1, 1 ) );
                }
            }
        }

        // clap on two and four, a roll at the end of each half
        if ( !intro )
        {
            song.events.push_back( synthNote( base + 4, eSynthEvent::Clap, 1, .9f ) );
            if ( fill )
            {
                static const float roll[4] = { .45f, .6f, .75f, .95f };
                for ( int i = 0; i < 4; ++i )
                {
                    song.events.push_back( synthNote( base + 12 + i, eSynthEvent::Clap, 1, roll[i] ) );
                }
            }
            else
            {
                song.events.push_back( synthNote( base + 12, eSynthEvent::Clap, 1, .9f ) );
            }
        }

        // open hats between the beats; quiet closed ones on the other sixteenths after the intro
        for ( int s = 0; s < 16; ++s )
        {
            if ( s % 4 == 2 )
            {
                song.events.push_back( synthNote( base + s, eSynthEvent::HatOpen, 1, .7f ) );
            }
            else if ( s % 2 == 1 && !intro )
            {
                song.events.push_back( synthNote( base + s, eSynthEvent::HatClosed, 1, .3f ) );
            }
        }

        // bass
        if ( !intro )
        {
            bool second = inLoop >= 8;
            Hit const * line = second ? bassB : bassA;
            int count = second ? int( sizeof( bassB ) / sizeof( bassB[0] ) ) : int( sizeof( bassA ) / sizeof( bassA[0] ) );
            for ( int i = 0; i < count; ++i )
            {
                song.events.push_back( synthNote( base + line[i].step, eSynthEvent::Bass, line[i].length,
                                                  line[i].velocity, roots[chord] + line[i].interval ) );
            }
        }

        // chord stabs, softer in the intro
        for ( Hit const & h: stabs )
        {
            eSynthEvent e = synthNote( base + h.step, eSynthEvent::Chord, h.length, h.velocity * ( intro ? .8f : 1.f ) );
            e.count = 4;
            for ( int n = 0; n < 4; ++n )
            {
                e.notes[n] = chords[chord][n];
            }
            song.events.push_back( e );
        }

        // arpeggio on every sixteenth after the intro; how loud it is depends on the intensity
        if ( !intro )
        {
            for ( int s = 0; s < 16; ++s )
            {
                int note = chords[chord][arpOrder[s % 8]] + 12;
                song.events.push_back( synthNote( base + s, eSynthEvent::Arp, 1, s % 4 == 0 ? .8f : .55f, note ) );
            }
        }
    }

    return song;
}
