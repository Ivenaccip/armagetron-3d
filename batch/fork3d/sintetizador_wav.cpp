// Armagetron 3D: renders the synthesized music of the rounds to a WAV file,
// with the same code the game uses (src/engine/eSynth.cpp). Nothing else from
// the game is needed, so it also builds in Colab (batch/fork3d/sintetizador_colab.ipynb).
//
// Build, from the root of the source tree:
//   g++ -O2 -std=c++17 -I src/engine batch/fork3d/sintetizador_wav.cpp src/engine/eSynth.cpp -o sintetizador_wav
//
// Use:
//   ./sintetizador_wav SALIDA.wav [SEGUNDOS] [GUION] [FRECUENCIA] [CANCION.txt]
//
// GUION simulates what happens in a round, as "second:what=value" separated by ';':
//   vel=0..1     intensity (speed, boost strip): brighter filters, arpeggio from about .35
//   aire=1|0     jumping: kick, clap and bass drop out, the lows go away
//   cabeza=1|0   upside down: everything muffled
//   vol=0..1.5   volume (the game uses .7)
// Example: "16:vel=1;24:vel=0;30:aire=1;31.5:aire=0;40:cabeza=1;44:cabeza=0"
// FRECUENCIA is the sample rate, 44100 by default (the game uses 22050 at medium sound quality).
//
// CANCION.txt replaces the built-in song. One instruction per line, '#' starts a comment:
//   tempo 124          beats per minute
//   swing 0.1          how late the off sixteenths come, as a share of a sixteenth (default 0)
//   pasos 128          length in sixteenths (by default: up to the end of the last note)
//   loop 64            where play continues after the end (default 0)
//   PASO PISTA DURACION FUERZA [NOTAS...]
// PASO is the sixteenth where the note starts, PISTA one of bombo, clap, hihat,
// hihat_abierto, bajo, acorde, arpegio, melodia, filtro, subida, platillo; DURACION
// in sixteenths, FUERZA 0..1 and NOTAS as MIDI numbers (60 is middle C; up to four
// for an acorde, up to two for the melodia). Example:
//   0 bombo 1 1
//   2 bajo 2 0.9 45
//   0 acorde 3 1 57 60 64 67
//   0 melodia 4 0.8 72 60
// filtro moves the song's filter to FUERZA (0 closed, 1 open) over DURACION
// sixteenths, or at once with DURACION 0. subida is a riser that lasts DURACION.

#include "eSynth.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace
{
struct ScriptEvent
{
    double      time = 0;
    std::string what;
    float       value = 0;
};

std::string Trim( std::string const & text )
{
    size_t first = text.find_first_not_of( " \t\r\n" );
    if ( first == std::string::npos )
    {
        return "";
    }
    size_t last = text.find_last_not_of( " \t\r\n" );
    return text.substr( first, last - first + 1 );
}

std::vector< ScriptEvent > ParseScript( std::string const & all )
{
    std::vector< ScriptEvent > events;
    size_t start = 0;
    while ( start <= all.size() )
    {
        size_t end = all.find( ';', start );
        if ( end == std::string::npos )
        {
            end = all.size();
        }
        std::string item = Trim( all.substr( start, end - start ) );
        start = end + 1;
        if ( item.empty() )
        {
            continue;
        }

        size_t colon = item.find( ':' );
        size_t equals = item.find( '=' );
        if ( colon == std::string::npos || equals == std::string::npos || equals < colon )
        {
            std::fprintf( stderr, "No entiendo \"%s\" en el guion (formato: segundo:cosa=valor)\n", item.c_str() );
            continue;
        }

        ScriptEvent e;
        e.time = std::atof( item.substr( 0, colon ).c_str() );
        e.what = Trim( item.substr( colon + 1, equals - colon - 1 ) );
        e.value = static_cast< float >( std::atof( item.substr( equals + 1 ).c_str() ) );
        events.push_back( e );
    }
    std::stable_sort( events.begin(), events.end(),
                      []( ScriptEvent const & a, ScriptEvent const & b ) { return a.time < b.time; } );
    return events;
}

void Apply( eSynth & synth, ScriptEvent const & e )
{
    if ( e.what == "vel" )
    {
        synth.SetIntensity( e.value );
    }
    else if ( e.what == "aire" )
    {
        synth.SetAirborne( e.value > .5f );
    }
    else if ( e.what == "cabeza" )
    {
        synth.SetInverted( e.value > .5f );
    }
    else if ( e.what == "vol" )
    {
        synth.SetVolume( e.value );
    }
    else
    {
        std::fprintf( stderr, "No conozco \"%s\" (usa vel, aire, cabeza o vol)\n", e.what.c_str() );
    }
}

int TrackFromName( std::string const & name )
{
    static const char * names[] = { "bombo",   "clap",    "hihat",  "hihat_abierto", "bajo",    "acorde",
                                    "arpegio", "melodia", "filtro", "subida",        "platillo" };
    static const int tracks[] = { eSynthEvent::Kick,  eSynthEvent::Clap,   eSynthEvent::HatClosed, eSynthEvent::HatOpen,
                                  eSynthEvent::Bass,  eSynthEvent::Chord,  eSynthEvent::Arp,       eSynthEvent::Lead,
                                  eSynthEvent::Filter, eSynthEvent::Riser, eSynthEvent::Crash };
    for ( int i = 0; i < static_cast< int >( sizeof( tracks ) / sizeof( tracks[0] ) ); ++i )
    {
        if ( name == names[i] )
        {
            return tracks[i];
        }
    }
    return -1;
}

bool LoadSong( char const * path, eSynthSong & song )
{
    std::FILE * f = std::fopen( path, "r" );
    if ( !f )
    {
        std::fprintf( stderr, "No puedo leer la canción %s\n", path );
        return false;
    }

    song = eSynthSong();
    song.steps = 0;
    int end = 0;
    int lineNumber = 0;
    char buffer[1024];
    while ( std::fgets( buffer, sizeof( buffer ), f ) )
    {
        ++lineNumber;
        std::string line = buffer;
        size_t hash = line.find( '#' );
        if ( hash != std::string::npos )
        {
            line.erase( hash );
        }
        std::istringstream in( line );
        std::string first;
        if ( !( in >> first ) )
        {
            continue;
        }
        if ( first == "tempo" )
        {
            in >> song.bpm;
            continue;
        }
        if ( first == "swing" )
        {
            in >> song.swing;
            continue;
        }
        if ( first == "pasos" )
        {
            in >> song.steps;
            continue;
        }
        if ( first == "loop" )
        {
            in >> song.loopStart;
            continue;
        }

        char * rest = nullptr;
        long step = std::strtol( first.c_str(), &rest, 10 );
        eSynthEvent e;
        std::string track;
        if ( !rest || *rest != 0 || step < 0 || !( in >> track >> e.length >> e.velocity ) )
        {
            std::fprintf( stderr, "%s, línea %d: no la entiendo\n", path, lineNumber );
            continue;
        }
        e.step = static_cast< int >( step );
        e.track = TrackFromName( track );
        if ( e.track < 0 )
        {
            std::fprintf( stderr, "%s, línea %d: no conozco la pista \"%s\"\n", path, lineNumber, track.c_str() );
            continue;
        }
        int note;
        while ( e.count < 4 && in >> note )
        {
            e.notes[e.count++] = note;
        }
        song.events.push_back( e );
        end = std::max( end, e.step + std::max( 1, e.length ) );
    }
    std::fclose( f );

    if ( song.steps <= 0 )
    {
        song.steps = std::max( 16, ( end + 15 ) / 16 * 16 ); // whole bars
    }
    return true;
}

void Put16( std::FILE * f, unsigned value )
{
    unsigned char bytes[2] = { static_cast< unsigned char >( value & 0xff ),
                               static_cast< unsigned char >( ( value >> 8 ) & 0xff ) };
    std::fwrite( bytes, 1, 2, f );
}

void Put32( std::FILE * f, unsigned long value )
{
    unsigned char bytes[4] = { static_cast< unsigned char >( value & 0xff ),
                               static_cast< unsigned char >( ( value >> 8 ) & 0xff ),
                               static_cast< unsigned char >( ( value >> 16 ) & 0xff ),
                               static_cast< unsigned char >( ( value >> 24 ) & 0xff ) };
    std::fwrite( bytes, 1, 4, f );
}

void PutTag( std::FILE * f, char const * tag )
{
    std::fwrite( tag, 1, 4, f );
}
}

int main( int argc, char ** argv )
{
    if ( argc < 2 )
    {
        std::fprintf( stderr, "Uso: %s SALIDA.wav [SEGUNDOS] [GUION] [FRECUENCIA] [CANCION.txt]\n", argv[0] );
        return 1;
    }

    char const * output = argv[1];
    double seconds = argc > 2 ? std::atof( argv[2] ) : 60;
    std::string script = argc > 3 ? argv[3] : "";
    int rate = argc > 4 ? std::atoi( argv[4] ) : 44100;
    char const * songPath = argc > 5 ? argv[5] : nullptr;

    if ( !( seconds > 0 && seconds <= 3600 ) )
    {
        std::fprintf( stderr, "SEGUNDOS tiene que estar entre 0 y 3600\n" );
        return 1;
    }
    if ( rate < 8000 || rate > 192000 )
    {
        std::fprintf( stderr, "FRECUENCIA tiene que estar entre 8000 y 192000\n" );
        return 1;
    }

    std::vector< ScriptEvent > events = ParseScript( script );

    eSynthSong song;
    if ( songPath )
    {
        if ( !LoadSong( songPath, song ) )
        {
            return 1;
        }
        std::printf( "Canción %s: %d notas, %.1f BPM, %d pasos\n", songPath, static_cast< int >( song.events.size() ),
                     song.bpm, song.steps );
    }

    std::FILE * f = std::fopen( output, "wb" );
    if ( !f )
    {
        std::fprintf( stderr, "No puedo escribir %s\n", output );
        return 1;
    }

    long frames = static_cast< long >( seconds * rate );
    unsigned long dataBytes = static_cast< unsigned long >( frames ) * 4;

    // WAV header: PCM, 16 bits, stereo
    PutTag( f, "RIFF" );
    Put32( f, 36 + dataBytes );
    PutTag( f, "WAVE" );
    PutTag( f, "fmt " );
    Put32( f, 16 );
    Put16( f, 1 );
    Put16( f, 2 );
    Put32( f, static_cast< unsigned long >( rate ) );
    Put32( f, static_cast< unsigned long >( rate ) * 4 );
    Put16( f, 4 );
    Put16( f, 16 );
    PutTag( f, "data" );
    Put32( f, dataBytes );

    eSynth synth;
    synth.SetSampleRate( rate );
    if ( songPath )
    {
        synth.SetSong( song );
    }
    synth.Play();

    int const block = 256;
    std::vector< float > left( block ), right( block );
    std::vector< unsigned char > bytes( block * 4 );
    size_t next = 0;
    float peak = 0;
    double sumSquares = 0;

    for ( long done = 0; done < frames; )
    {
        double now = static_cast< double >( done ) / rate;
        while ( next < events.size() && events[next].time <= now )
        {
            Apply( synth, events[next++] );
        }

        int n = static_cast< int >( std::min< long >( block, frames - done ) );
        synth.Render( &left[0], &right[0], n );

        for ( int i = 0; i < n; ++i )
        {
            float l = std::max( -1.f, std::min( 1.f, left[i] ) );
            float r = std::max( -1.f, std::min( 1.f, right[i] ) );
            peak = std::max( peak, std::max( std::fabs( l ), std::fabs( r ) ) );
            sumSquares += .5 * ( l * l + r * r );
            int li = static_cast< int >( std::lround( l * 32767 ) );
            int ri = static_cast< int >( std::lround( r * 32767 ) );
            unsigned lu = static_cast< unsigned >( li ) & 0xffff;
            unsigned ru = static_cast< unsigned >( ri ) & 0xffff;
            bytes[4 * i] = static_cast< unsigned char >( lu & 0xff );
            bytes[4 * i + 1] = static_cast< unsigned char >( lu >> 8 );
            bytes[4 * i + 2] = static_cast< unsigned char >( ru & 0xff );
            bytes[4 * i + 3] = static_cast< unsigned char >( ru >> 8 );
        }
        std::fwrite( &bytes[0], 1, static_cast< size_t >( n ) * 4, f );
        done += n;
    }

    std::fclose( f );

    double rms = std::sqrt( sumSquares / std::max( 1L, frames ) );
    std::printf( "Listo: %s, %.1f s a %d Hz, pico %.2f, nivel medio %.2f\n", output, seconds, rate, peak, rms );
    return 0;
}
