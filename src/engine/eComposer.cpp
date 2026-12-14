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

// 3D fork: the composer of the match music, see eComposer.h. Every function here has a
// twin with the same job in batch/fork3d/compositor.py (version 2); the names of the
// Python ones are in the comments, so a change to the rules can be made in both.

#include "eComposer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
// *******************************************************************************************
// random numbers

//! splitmix64: small, fast, and the same numbers on every machine
class ComposerRandom
{
public:
    explicit ComposerRandom( std::uint64_t seed )
        : state_( seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull )
    {
    }

    std::uint64_t Next()
    {
        std::uint64_t z = ( state_ += 0x9E3779B97F4A7C15ull );
        z = ( z ^ ( z >> 30 ) ) * 0xBF58476D1CE4E5B9ull;
        z = ( z ^ ( z >> 27 ) ) * 0x94D049BB133111EBull;
        return z ^ ( z >> 31 );
    }

    //! 0 <= x < 1
    double Uniform()
    {
        return static_cast< double >( Next() >> 11 ) * ( 1.0 / 9007199254740992.0 );
    }

    //! low <= n < high
    int Integer( int low, int high )
    {
        if ( high <= low )
        {
            return low;
        }
        return low + static_cast< int >( Next() % static_cast< std::uint64_t >( high - low ) );
    }

    //! an index, more likely the bigger its weight
    int Weighted( std::vector< double > const & weights )
    {
        double total = 0;
        for ( double w: weights )
        {
            total += w;
        }
        double x = Uniform() * total;
        for ( size_t i = 0; i < weights.size(); ++i )
        {
            x -= weights[i];
            if ( x < 0 )
            {
                return static_cast< int >( i );
            }
        }
        return static_cast< int >( weights.size() ) - 1;
    }

private:
    std::uint64_t state_;
};

//! a seed for one of the independent streams of random numbers of a song
std::uint64_t ComposerStream( unsigned int seed, int stream )
{
    return ( static_cast< std::uint64_t >( seed ) << 32 ) ^ static_cast< std::uint64_t >( stream * 2654435761u );
}

// *******************************************************************************************
// notes, chords and keys

char const * const composerNoteNames[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
char const * const composerDegreeNames[12] = { "I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII" };

enum ComposerQuality { QualityMajor, QualityMinor, QualityDominant7, QualityMajor7, QualityMinor7 };
char const * const composerQualityNames[5] = { "", "m", "7", "maj7", "m7" };
int const composerQualityIntervals[5][4] = { { 0, 4, 7, -1 }, { 0, 3, 7, -1 }, { 0, 4, 7, 10 }, { 0, 4, 7, 11 }, { 0, 3, 7, 10 } };
int const composerMinorScale[7] = { 0, 2, 3, 5, 7, 8, 10 };

int Pc( int note )
{
    return ( note % 12 + 12 ) % 12;
}

//! sets of pitch classes are 12 bits
bool Has( int set, int note )
{
    return ( ( set >> Pc( note ) ) & 1 ) != 0;
}

int Bit( int note )
{
    return 1 << Pc( note );
}

bool IsMajor( ComposerQuality q )
{
    return q == QualityMajor || q == QualityDominant7 || q == QualityMajor7;
}

//! leer_grado: "bVImaj7" -> 8, major seventh; "iv7" -> 5, minor seventh; "i" -> 0, minor
bool ReadDegree( std::string text, int & interval, ComposerQuality & quality )
{
    std::string suffix;
    if ( text.size() >= 4 && text.compare( text.size() - 4, 4, "maj7" ) == 0 )
    {
        suffix = "maj7";
        text.erase( text.size() - 4 );
    }
    else if ( !text.empty() && text[ text.size() - 1 ] == '7' )
    {
        suffix = "7";
        text.erase( text.size() - 1 );
    }
    std::string accidental;
    if ( !text.empty() && ( text[0] == 'b' || text[0] == '#' ) )
    {
        accidental = text.substr( 0, 1 );
        text.erase( 0, 1 );
    }
    if ( text.empty() )
    {
        return false;
    }

    bool lower = true, cased = false;
    std::string upper = accidental;
    for ( char c: text )
    {
        unsigned char u = static_cast< unsigned char >( c );
        if ( std::islower( u ) )
        {
            cased = true;
        }
        else if ( std::isupper( u ) )
        {
            cased = true;
            lower = false;
        }
        upper += static_cast< char >( std::toupper( u ) );
    }
    lower = lower && cased;

    interval = -1;
    for ( int i = 0; i < 12; ++i )
    {
        if ( upper == composerDegreeNames[i] )
        {
            interval = i;
        }
    }
    if ( interval < 0 )
    {
        return false;
    }
    if ( lower )
    {
        quality = suffix == "7" ? QualityMinor7 : QualityMinor;
    }
    else
    {
        quality = suffix == "maj7" ? QualityMajor7 : ( suffix == "7" ? QualityDominant7 : QualityMajor );
    }
    return true;
}

//! escala_local: the natural minor scale of the key, with the notes of the chord that are
//! not in it instead of their neighbors (over V the harmonic minor, over bII the phrygian...).
//! The tonic is never taken out
int LocalScale( int tonic, int chord )
{
    int scale = 0;
    for ( int i: composerMinorScale )
    {
        scale |= Bit( tonic + i );
    }
    for ( int c = 0; c < 12; ++c )
    {
        if ( !Has( chord, c ) || Has( scale, c ) )
        {
            continue;
        }
        int below = Pc( c - 1 ), above = Pc( c + 1 );
        if ( Has( scale, below ) && below != Pc( tonic ) && !Has( chord, below ) )
        {
            scale &= ~Bit( below );
        }
        else if ( Has( scale, above ) && above != Pc( tonic ) && !Has( chord, above ) )
        {
            scale &= ~Bit( above );
        }
        scale |= Bit( c );
    }
    return scale;
}

// *******************************************************************************************
// the chain of chords

//! a chord that differs in a single note (P, L or R), as in film scores
struct Triad
{
    int  root;
    bool major;
};

bool SameTriad( Triad a, Triad b )
{
    return a.root == b.root && a.major == b.major;
}

Triad MakeTriad( int interval, ComposerQuality quality )
{
    Triad t;
    t.root = Pc( interval );
    t.major = IsMajor( quality );
    return t;
}

//! P: A minor <-> A major. R: A minor <-> C major. L: A minor <-> F major
Triad Transform( char which, Triad t )
{
    Triad r;
    r.major = !t.major;
    if ( which == 'P' )
    {
        r.root = t.root;
    }
    else if ( which == 'R' )
    {
        r.root = Pc( t.root + ( t.major ? 9 : 3 ) );
    }
    else
    {
        r.root = Pc( t.root + ( t.major ? 4 : 8 ) );
    }
    return r;
}

//! relacion_neorriemanniana: "P", "L" or "R" if a single note changes, two letters if it
//! takes two of them, "=" for the same triad, "" if they are farther apart
std::string Relation( Triad a, Triad b )
{
    static char const letters[3] = { 'P', 'L', 'R' };
    if ( SameTriad( a, b ) )
    {
        return "=";
    }
    for ( char x: letters )
    {
        if ( SameTriad( Transform( x, a ), b ) )
        {
            return std::string( 1, x );
        }
    }
    for ( char x: letters )
    {
        for ( char y: letters )
        {
            if ( x != y && SameTriad( Transform( y, Transform( x, a ) ), b ) )
            {
                return std::string( 1, x ) + y;
            }
        }
    }
    return "";
}

//! cadena: the chords of the profile and how likely each one is to follow another
struct Chain
{
    std::vector< std::string >                             labels;
    std::vector< int >                                     intervals;
    std::vector< ComposerQuality >                         qualities;
    std::vector< std::vector< std::pair< int, double > > > next;

    int Find( std::string const & label ) const
    {
        for ( size_t i = 0; i < labels.size(); ++i )
        {
            if ( labels[i] == label )
            {
                return static_cast< int >( i );
            }
        }
        return -1;
    }

    int Add( std::string const & label, int interval, ComposerQuality quality )
    {
        int found = Find( label );
        if ( found >= 0 )
        {
            return found;
        }
        labels.push_back( label );
        intervals.push_back( interval );
        qualities.push_back( quality );
        next.push_back( std::vector< std::pair< int, double > >() );
        return static_cast< int >( labels.size() ) - 1;
    }

    bool Goes( int from, int to ) const
    {
        for ( std::pair< int, double > const & n: next[from] )
        {
            if ( n.first == to )
            {
                return true;
            }
        }
        return false;
    }

    double Probability( int from, int to ) const
    {
        double total = 0, mine = 0;
        for ( std::pair< int, double > const & n: next[from] )
        {
            total += n.second;
            if ( n.first == to )
            {
                mine += n.second;
            }
        }
        return total > 0 ? mine / total : 0;
    }

    int Pick( ComposerRandom & random, int from ) const
    {
        std::vector< double > weights;
        for ( std::pair< int, double > const & n: next[from] )
        {
            weights.push_back( n.second );
        }
        return next[from][ random.Weighted( weights ) ].first;
    }

    std::string Name( int label, int tonic ) const
    {
        return std::string( composerNoteNames[ Pc( tonic + intervals[label] ) ] ) + composerQualityNames[ qualities[label] ];
    }
};

Chain BuildChain( eComposerProfile const & profile, bool minorOnly, float adventure, float cinema )
{
    Chain chain;
    for ( int i = 0; i < profile.changeCount; ++i )
    {
        eComposerProfile::Change const & change = profile.changes[i];
        int             ia, ib;
        ComposerQuality qa, qb;
        if ( change.count < 2 || !ReadDegree( change.from, ia, qa ) || !ReadDegree( change.to, ib, qb ) )
        {
            continue;
        }
        if ( minorOnly && ( ( ia == 0 && IsMajor( qa ) ) || ( ib == 0 && IsMajor( qb ) ) ) )
        {
            continue;
        }
        double      weight = std::pow( static_cast< double >( change.count ), 1.0 / std::max( adventure, .1f ) );
        std::string relation = Relation( MakeTriad( ia, qa ), MakeTriad( ib, qb ) );
        if ( relation.size() == 1 && relation != "=" )
        {
            weight *= 1 + .8 * cinema;
        }
        else if ( relation.size() == 2 )
        {
            weight *= 1 + .3 * cinema;
        }
        int a = chain.Add( change.from, ia, qa );
        int b = chain.Add( change.to, ib, qb );
        chain.next[a].push_back( std::make_pair( b, weight ) );
    }
    return chain;
}

//! _tonica: the first chord, the most used minor chord on the tonic that leads somewhere
int StartChord( eComposerProfile const & profile, Chain const & chain )
{
    for ( int i = 0; i < profile.mostUsedCount; ++i )
    {
        int             interval;
        ComposerQuality quality;
        int             label = chain.Find( profile.mostUsed[i] );
        if ( label >= 0 && !chain.next[label].empty() && ReadDegree( profile.mostUsed[i], interval, quality ) &&
             interval == 0 && ( quality == QualityMinor || quality == QualityMinor7 ) )
        {
            return label;
        }
    }
    int    best = -1;
    double bestTotal = -1;
    for ( size_t label = 0; label < chain.labels.size(); ++label )
    {
        if ( chain.next[label].empty() )
        {
            continue;
        }
        double total = 0;
        for ( std::pair< int, double > const & n: chain.next[label] )
        {
            total += n.second;
        }
        if ( total > bestTotal )
        {
            bestTotal = total;
            best = static_cast< int >( label );
        }
    }
    return best;
}

//! frase: eight bars of chords starting on 'from'; the ones that end on a chord that usually
//! goes to 'backTo' are preferred, so the phrase closes and comes back on its own
bool Phrase( ComposerRandom & random, Chain const & chain, int from, int backTo, std::vector< double > const & lengthWeights,
             std::vector< int > & result )
{
    static int const lengths[3] = { 1, 2, 4 };
    int const        bars = 8;
    std::vector< std::vector< int > > good, fine;
    for ( int attempt = 0; attempt < 400; ++attempt )
    {
        std::vector< int > chords;
        int                current = from;
        while ( static_cast< int >( chords.size() ) < bars )
        {
            int length = std::min( lengths[ random.Weighted( lengthWeights ) ], bars - static_cast< int >( chords.size() ) );
            chords.insert( chords.end(), length, current );
            if ( static_cast< int >( chords.size() ) >= bars || chain.next[current].empty() )
            {
                break;
            }
            current = chain.Pick( random, current );
        }
        std::set< int > distinct( chords.begin(), chords.end() );
        if ( static_cast< int >( chords.size() ) < bars || distinct.size() < 2 || distinct.size() > 4 )
        {
            continue;
        }
        if ( chords.back() != backTo && chain.Goes( chords.back(), backTo ) )
        {
            good.push_back( chords );
            if ( good.size() >= 12 )
            {
                break;
            }
        }
        else
        {
            fine.push_back( chords );
        }
    }
    std::vector< std::vector< int > > const & options = good.empty() ? fine : good;
    if ( options.empty() )
    {
        return false;
    }
    result = options[ random.Integer( 0, static_cast< int >( options.size() ) ) ];
    return true;
}

//! _tempo: around the tempo of the reference songs with a beat; 122 if none fits
float ProfileTempo( eComposerProfile const & profile )
{
    std::vector< float > tempos;
    for ( int i = 0; i < profile.tempoCount; ++i )
    {
        if ( profile.tempos[i] >= 100 && profile.tempos[i] <= 135 )
        {
            tempos.push_back( profile.tempos[i] );
        }
    }
    if ( tempos.empty() )
    {
        return 122;
    }
    std::sort( tempos.begin(), tempos.end() );
    size_t n = tempos.size();
    float  median = n % 2 ? tempos[n / 2] : ( tempos[n / 2 - 1] + tempos[n / 2] ) / 2;
    return std::round( median * 10 ) / 10;
}

//! Armonia: what a bar needs to be written over: its chord, its scale and the bass
struct Harmony
{
    int             label = 0;
    int             root = 0;  //!< pitch class
    ComposerQuality quality = QualityMinor;
    int             size = 3;  //!< notes in the chord
    int             notes = 0; //!< pitch classes of the chord
    int             scale = 0;
    int             bass = 36; //!< the root in the bass register (MIDI note)
};

Harmony MakeHarmony( int tonic, Chain const & chain, int label )
{
    Harmony h;
    h.label = label;
    h.quality = chain.qualities[label];
    h.root = Pc( tonic + chain.intervals[label] );
    h.size = ( h.quality == QualityMajor || h.quality == QualityMinor ) ? 3 : 4;
    for ( int i = 0; i < h.size; ++i )
    {
        h.notes |= Bit( h.root + composerQualityIntervals[ h.quality ][i] );
    }
    h.scale = LocalScale( tonic, h.notes );
    h.bass = 36 + Pc( h.root - 36 );
    return h;
}

std::vector< Harmony > MakeHarmonies( int tonic, Chain const & chain, std::vector< int > const & labels )
{
    std::vector< Harmony > result;
    for ( int label: labels )
    {
        result.push_back( MakeHarmony( tonic, chain, label ) );
    }
    return result;
}

//! the harmony under a sixteenth of a phrase
Harmony const & At( std::vector< Harmony > const & harmonies, int step )
{
    int bar = std::max( step, 0 ) / 16;
    return harmonies[ std::min( bar, static_cast< int >( harmonies.size() ) - 1 ) ];
}

// *******************************************************************************************
// voice leading

//! _posiciones: every close position of the chord with its lowest note from 'low' to low + 11
//! and its highest up to 'high'
std::vector< std::vector< int > > Positions( int notes, int low = 52, int high = 71 )
{
    std::vector< int > order;
    for ( int pc = 0; pc < 12; ++pc )
    {
        if ( Has( notes, pc ) )
        {
            order.push_back( pc );
        }
    }
    std::vector< std::vector< int > > result;
    for ( size_t i = 0; i < order.size(); ++i )
    {
        std::vector< int > turn( order.begin() + i, order.end() );
        turn.insert( turn.end(), order.begin(), order.begin() + i );
        for ( int first = low; first < low + 12; ++first )
        {
            if ( Pc( first ) != turn[0] )
            {
                continue;
            }
            std::vector< int > position( 1, first );
            for ( size_t j = 1; j < turn.size(); ++j )
            {
                int up = Pc( turn[j] - position.back() );
                position.push_back( position.back() + ( up ? up : 12 ) );
            }
            if ( position.back() <= high )
            {
                result.push_back( position );
            }
        }
    }
    return result;
}

//! _distancia_voces: how far the voices move from a to b
double VoiceDistance( std::vector< int > const & a, std::vector< int > const & b )
{
    double there = 0, back = 0;
    for ( int x: b )
    {
        int best = 1000;
        for ( int y: a )
        {
            best = std::min( best, std::abs( x - y ) );
        }
        there += best;
    }
    for ( int x: a )
    {
        int best = 1000;
        for ( int y: b )
        {
            best = std::min( best, std::abs( x - y ) );
        }
        back += best;
    }
    return ( there + back ) / 2;
}

//! conducir_voces: each chord in the position that moves least from the one before,
//! without wandering far from the middle of the register
std::vector< std::vector< int > > VoiceChords( std::vector< int > const & chords )
{
    std::vector< std::vector< int > > result;
    std::vector< int >                previous;
    for ( int notes: chords )
    {
        std::vector< std::vector< int > > options = Positions( notes );
        size_t best = 0;
        double bestCost = 1E18;
        for ( size_t i = 0; i < options.size(); ++i )
        {
            double sum = 0;
            for ( int n: options[i] )
            {
                sum += n;
            }
            double cost = ( previous.empty() ? 0 : VoiceDistance( previous, options[i] ) ) + .3 * std::fabs( sum / options[i].size() - 62 );
            if ( cost < bestCost )
            {
                bestCost = cost;
                best = i;
            }
        }
        previous = options[best];
        result.push_back( previous );
    }
    return result;
}

// *******************************************************************************************
// melody tools

struct Note
{
    int step;   //!< sixteenths from the start of the phrase
    int length;
    int pitch;  //!< MIDI note
};

struct Attack
{
    int step;
    int length;
};

struct Range
{
    int low, high;
};

//! registro_melodia: the tonic between E4 and D#5, a fourth below it and an octave above
Range MelodyRange( int tonic )
{
    int   t = 64 + Pc( tonic - 64 );
    Range r;
    r.low = t - 5;
    r.high = t + 12;
    return r;
}

//! mover: up (or down) so many notes of the scale
int Move( int note, int steps, int scale )
{
    int n = note;
    int direction = steps > 0 ? 1 : -1;
    for ( int i = 0; i < std::abs( steps ); ++i )
    {
        n += direction;
        while ( !Has( scale, n ) )
        {
            n += direction;
        }
    }
    return n;
}

//! pasos_entre: how many notes of the scale from a to b, with a sign
int StepsBetween( int a, int b, int scale )
{
    if ( a == b )
    {
        return 0;
    }
    int direction = b > a ? 1 : -1;
    int count = 0;
    for ( int n = a + direction; n != b + direction; n += direction )
    {
        if ( Has( scale, n ) )
        {
            ++count;
        }
    }
    return count * direction;
}

//! de_la_escala: the note itself if it is in the scale, otherwise its neighbor in the scale
int InScale( int note, int scale, int direction = 1 )
{
    if ( Has( scale, note ) )
    {
        return note;
    }
    return Move( note, direction >= 0 ? 1 : -1, scale );
}

//! del_acorde: the nearest note of the chord; on a tie, the one in 'direction' (its sign)
int ChordTone( int note, int chord, int direction = 0 )
{
    int    best = note;
    double bestDistance = 1E9;
    for ( int n = note - 7; n <= note + 7; ++n )
    {
        if ( !Has( chord, n ) )
        {
            continue;
        }
        double d = std::abs( n - note ) + ( direction != 0 && ( n - note ) * direction < 0 ? .5 : 0 );
        if ( d < bestDistance )
        {
            bestDistance = d;
            best = n;
        }
    }
    return best;
}

int InRange( int note, Range r )
{
    while ( note > r.high )
    {
        note -= 12;
    }
    while ( note < r.low )
    {
        note += 12;
    }
    return note;
}

//! es_fuerte: on a beat, or long
bool Strong( int step, int length )
{
    return step % 4 == 0 || length >= 3;
}

//! nota_de_llegada: where a phrase ends: the tonic if it is in the chord; otherwise the note
//! of the chord nearest to the tonic (below it on a tie, like a leading tone)
int Arrival( int tonic, Harmony const & h )
{
    int t = Pc( tonic );
    if ( Has( h.notes, t ) )
    {
        return t;
    }
    int best = 0, bestDistance = 99, bestAbove = 99;
    for ( int pc = 0; pc < 12; ++pc )
    {
        if ( !Has( h.notes, pc ) )
        {
            continue;
        }
        int up = Pc( pc - t ), down = Pc( t - pc );
        int distance = std::min( up, down );
        int above = up < 6 ? 1 : 0;
        if ( distance < bestDistance || ( distance == bestDistance && above < bestAbove ) )
        {
            best = pc;
            bestDistance = distance;
            bestAbove = above;
        }
    }
    return best;
}

//! euclides: 'hits' notes spread as evenly as possible over 'steps' (a euclidean rhythm),
//! turned by 'rotate' steps. Euclid( 3, 8 ) is the tresillo: 0, 3, 6
std::vector< int > Euclid( int hits, int steps = 16, int rotate = 0 )
{
    hits = std::max( 0, std::min( hits, steps ) );
    std::vector< int > positions;
    for ( int j = 0; j < hits; ++j )
    {
        positions.push_back( ( ( j * steps + hits - 1 ) / hits + rotate ) % steps );
    }
    std::sort( positions.begin(), positions.end() );
    return positions;
}

//! _ritmo: a bar of rhythm, a euclidean one turned at random, starting near the beginning
std::vector< int > BarRhythm( ComposerRandom & random, int hits, int firstBefore = 4 )
{
    for ( int i = 0; i < 16; ++i )
    {
        std::vector< int > positions = Euclid( hits, 16, random.Integer( 0, 16 ) );
        if ( !positions.empty() && positions[0] < firstBefore )
        {
            return positions;
        }
    }
    return Euclid( hits );
}

std::vector< int > Shifted( std::vector< int > steps, int by )
{
    for ( int & s: steps )
    {
        s += by;
    }
    return steps;
}

//! _con_largos: quick notes are tied; the others leave a breath and last up to 'maxLength',
//! except the ends of ideas ('held'), which are sustained
std::vector< Attack > WithLengths( std::vector< int > const & steps, int end, int maxLength, std::set< int > const & held )
{
    std::vector< Attack > result;
    for ( size_t i = 0; i < steps.size(); ++i )
    {
        int next = i + 1 < steps.size() ? steps[i + 1] : end;
        int gap = next - steps[i];
        int length;
        if ( gap <= 2 )
        {
            length = gap;
        }
        else if ( held.count( static_cast< int >( i ) ) )
        {
            length = gap > 6 ? gap - 2 : gap - 1;
        }
        else
        {
            length = std::min( gap - 1, maxLength );
        }
        Attack a;
        a.step = steps[i];
        a.length = std::max( 1, length );
        result.push_back( a );
    }
    return result;
}

std::vector< Attack > Slice( std::vector< Attack > const & attacks, size_t from, size_t to )
{
    from = std::min( from, attacks.size() );
    to = std::min( std::max( to, from ), attacks.size() );
    return std::vector< Attack >( attacks.begin() + from, attacks.begin() + to );
}

//! steps in the scale and how often they come up: mostly stepwise
int DrawLeap( ComposerRandom & random )
{
    static int const    leaps[9] = { 0, 1, -1, 2, -2, 3, -3, 4, -4 };
    static double const weights[9] = { .1, .22, .22, .13, .13, .07, .07, .03, .03 };
    double              x = random.Uniform();
    for ( int i = 0; i < 9; ++i )
    {
        x -= weights[i];
        if ( x < 0 )
        {
            return leaps[i];
        }
    }
    return leaps[8];
}

//! _salto_valido: the rules for every step of the melody
bool ValidStep( int a, int b, Harmony const & h, int previousLeap )
{
    int d = b - a;
    if ( std::abs( d ) > 12 || std::abs( d ) == 6 ) // more than an octave, or a tritone
    {
        return false;
    }
    if ( std::abs( d ) == 3 && std::abs( StepsBetween( a, b, h.scale ) ) == 1 ) // augmented second
    {
        return false;
    }
    if ( !Has( h.notes, b ) && std::abs( d ) > 2 ) // a note that is not in the chord comes by step
    {
        return false;
    }
    if ( std::abs( previousLeap ) >= 5 && !( d * previousLeap < 0 && std::abs( d ) <= 3 ) ) // a leap is filled in
    {
        return false;
    }
    return true;
}

//! _siguiente
int NextNote( ComposerRandom & random, int current, int previousLeap, Harmony const & h, bool strong, Range r )
{
    for ( int attempt = 0; attempt < 12; ++attempt )
    {
        int k = std::abs( previousLeap ) >= 5 ? ( previousLeap > 0 ? -1 : 1 ) * ( 1 + attempt % 2 ) : DrawLeap( random );
        int n = k ? Move( current, k, h.scale ) : InScale( current, h.scale );
        if ( strong )
        {
            n = ChordTone( n, h.notes, k );
        }
        if ( r.low <= n && n <= r.high && ValidStep( current, n, h, previousLeap ) )
        {
            return n;
        }
    }
    return InRange( ChordTone( current, h.notes ), r );
}

//! _paseo: new pitches for some attacks: mostly stepwise, chord notes on strong beats and
//! every big leap filled in the other way. Starts on 'start', or goes on from 'previous' (if >= 0)
std::vector< int > Walk( ComposerRandom & random, std::vector< Attack > const & attacks, std::vector< Harmony > const & harmonies,
                         Range r, int start, int previous )
{
    std::vector< int > notes;
    int                current = previous, previousLeap = 0;
    for ( Attack const & a: attacks )
    {
        Harmony const & h = At( harmonies, a.step );
        bool            strong = Strong( a.step, a.length );
        int             n;
        if ( current < 0 )
        {
            n = InRange( strong ? ChordTone( start, h.notes ) : InScale( start, h.scale ), r );
        }
        else
        {
            n = NextNote( random, current, previousLeap, h, strong, r );
            previousLeap = n - current;
        }
        notes.push_back( n );
        current = n;
    }
    return notes;
}

//! _reubicar: the same figure (the same steps of the scale from note to note) on other attacks
//! and another harmony, starting 'up' notes of the scale higher. Strong beats fit the chord
std::vector< int > Relocate( std::vector< int > const & source, std::vector< Attack > const & sourceAttacks,
                             std::vector< Attack > const & attacks, std::vector< Harmony > const & harmonies, Range r, int up )
{
    std::vector< int > notes;
    for ( size_t i = 0; i < attacks.size() && i < source.size(); ++i )
    {
        Harmony const & h = At( harmonies, attacks[i].step );
        int             k, n;
        if ( i == 0 )
        {
            k = up;
            n = up ? Move( source[0], up, h.scale ) : InScale( source[0], h.scale );
        }
        else
        {
            k = StepsBetween( source[i - 1], source[i], At( harmonies, sourceAttacks[i].step ).scale );
            n = k ? Move( notes.back(), k, h.scale ) : InScale( notes.back(), h.scale );
        }
        if ( Strong( attacks[i].step, attacks[i].length ) )
        {
            n = ChordTone( n, h.notes, k );
        }
        notes.push_back( InRange( n, r ) );
    }
    return notes;
}

//! _cadencia: by steps from 'previous' to the arrival note, which goes on the last attack
std::vector< int > Cadence( int previous, std::vector< Attack > const & attacks, std::vector< Harmony > const & harmonies, Range r,
                            int goalPc )
{
    int goal = -1;
    for ( int n = r.low; n <= r.high; ++n )
    {
        if ( Pc( n ) == goalPc && ( goal < 0 || std::abs( n - ( previous - 3 ) ) < std::abs( goal - ( previous - 3 ) ) ) )
        {
            goal = n;
        }
    }
    std::vector< int > notes;
    if ( attacks.empty() )
    {
        return notes;
    }
    int total = StepsBetween( previous, goal, At( harmonies, attacks.back().step ).scale );
    int before = static_cast< int >( attacks.size() ) - 1;
    for ( int j = 0; j < before; ++j )
    {
        Harmony const & h = At( harmonies, attacks[j].step );
        int             k = total ? static_cast< int >( std::nearbyint( ( j + 1 ) * static_cast< double >( total ) / ( before + 1 ) ) )
                                  : ( j % 2 == 0 ? 1 : 0 ); // already there: up and back
        int n = k ? Move( previous, k, h.scale ) : InScale( previous, h.scale );
        if ( Strong( attacks[j].step, attacks[j].length ) )
        {
            n = ChordTone( n, h.notes, total ? total : 1 );
        }
        notes.push_back( InRange( n, r ) );
    }
    notes.push_back( goal );
    return notes;
}

std::vector< Note > Join( std::vector< Attack > const & attacks, std::vector< int > const & pitches )
{
    std::vector< Note > notes;
    for ( size_t i = 0; i < attacks.size() && i < pitches.size(); ++i )
    {
        Note n;
        n.step = attacks[i].step;
        n.length = attacks[i].length;
        n.pitch = pitches[i];
        notes.push_back( n );
    }
    return notes;
}

void Append( std::vector< int > & to, std::vector< int > const & more )
{
    to.insert( to.end(), more.begin(), more.end() );
}

// *******************************************************************************************
// the two shapes of melody

//! _melodia_oracion: eight bars shaped like a sentence: an idea (bars 1-2), the idea again
//! (3-4), pieces of the idea going up in sequence (5-6) and a cadence (7-8)
std::vector< Note > Sentence( ComposerRandom & random, std::vector< Harmony > const & harmonies, Range r, int tonic )
{
    std::vector< int > r1 = BarRhythm( random, random.Integer( 3, 7 ) );
    std::vector< int > r2 = Shifted( BarRhythm( random, random.Integer( 2, 4 ) ), 16 );
    std::vector< int > motif = r1;
    Append( motif, r2 );

    std::vector< int > source, starts;
    if ( random.Uniform() < .55 )
    {
        source = r1;
        starts.push_back( 64 );
        starts.push_back( 80 );
    }
    else
    {
        for ( int p: r1 )
        {
            if ( p < 8 )
            {
                source.push_back( p );
            }
        }
        if ( source.size() < 2 )
        {
            std::set< int > halves;
            for ( int p: r1 )
            {
                halves.insert( p / 2 );
            }
            source.assign( halves.begin(), halves.end() );
        }
        for ( int s = 64; s < 96; s += 8 )
        {
            starts.push_back( s );
        }
    }
    static int const cadences[5][4] = { { 0, 4, 8, 12 }, { 0, 3, 6, 10 }, { 0, 6, 8, 12 }, { 2, 4, 8, 12 }, { 0, 4, 10, -1 } };
    int const *      cadence = cadences[ random.Integer( 0, 5 ) ];

    std::vector< int > steps = motif;
    Append( steps, Shifted( motif, 32 ) );
    for ( int s: starts )
    {
        Append( steps, Shifted( source, s ) );
    }
    for ( int i = 0; i < 4 && cadence[i] >= 0; ++i )
    {
        steps.push_back( 96 + cadence[i] );
    }
    steps.push_back( 112 );

    int             n = static_cast< int >( motif.size() );
    std::set< int > held;
    held.insert( n - 1 );
    held.insert( 2 * n - 1 );
    held.insert( static_cast< int >( steps.size() ) - 1 );
    static int const      maxLengths[3] = { 2, 3, 4 };
    std::vector< Attack > attacks = WithLengths( steps, 128, maxLengths[ random.Integer( 0, 3 ) ], held );

    std::vector< int > options;
    for ( int x = r.low + 3; x < r.low + 11; ++x )
    {
        if ( Has( harmonies[0].notes, x ) )
        {
            options.push_back( x );
        }
    }
    int start = options.empty() ? r.low + 5 : options[ random.Integer( 0, static_cast< int >( options.size() ) ) ];
    std::vector< int > idea = Walk( random, Slice( attacks, 0, n ), harmonies, r, start, -1 );
    static int const   ups[3] = { 0, 0, 1 };
    std::vector< int > copy = Relocate( idea, Slice( attacks, 0, n ), Slice( attacks, n, 2 * n ), harmonies, r, ups[ random.Integer( 0, 3 ) ] );

    size_t             k = source.size();
    int                sequence = starts.size() == 4 ? 1 : 1 + random.Integer( 0, 2 );
    std::vector< int > ideaStart( idea.begin(), idea.begin() + std::min( k, idea.size() ) );
    std::vector< int > pieces;
    size_t             pos = 2 * n;
    for ( size_t j = 0; j < starts.size(); ++j )
    {
        Append( pieces, Relocate( ideaStart, Slice( attacks, 0, k ), Slice( attacks, pos, pos + k ), harmonies, r, sequence * static_cast< int >( j ) ) );
        pos += k;
    }

    int previous = pieces.empty() ? idea.back() : pieces.back();
    std::vector< int > ending = Cadence( previous, Slice( attacks, pos, attacks.size() ), harmonies, r, Arrival( tonic, harmonies.back() ) );

    std::vector< int > pitches = idea;
    Append( pitches, copy );
    Append( pitches, pieces );
    Append( pitches, ending );
    return Join( attacks, pitches );
}

//! _melodia_periodo: eight bars shaped like a period: a question (idea, more, and a long note
//! that stays open) and an answer (the idea again and a cadence to the tonic). Slower and
//! lower than the A
std::vector< Note > Period( ComposerRandom & random, std::vector< Harmony > const & harmonies, Range r, int tonic )
{
    Range low = r;
    low.high = r.high - 3;

    std::vector< int > r1 = BarRhythm( random, random.Integer( 2, 4 ) );
    std::vector< int > r2 = Shifted( BarRhythm( random, random.Integer( 1, 3 ) ), 16 );
    std::vector< int > r3 = Shifted( BarRhythm( random, random.Integer( 2, 4 ) ), 32 );
    std::vector< int > r7 = Shifted( BarRhythm( random, random.Integer( 2, 4 ) ), 96 );
    std::vector< int > ideaRhythm = r1;
    Append( ideaRhythm, r2 );

    std::vector< int > steps = ideaRhythm;
    Append( steps, r3 );
    steps.push_back( 48 );
    Append( steps, Shifted( ideaRhythm, 64 ) );
    Append( steps, r7 );
    steps.push_back( 112 );

    int             n = static_cast< int >( ideaRhythm.size() );
    int             question = n + static_cast< int >( r3.size() );
    std::set< int > held;
    held.insert( n - 1 );
    held.insert( question );
    held.insert( question + n );
    held.insert( static_cast< int >( steps.size() ) - 1 );
    static int const      maxLengths[3] = { 3, 4, 6 };
    std::vector< Attack > attacks = WithLengths( steps, 128, maxLengths[ random.Integer( 0, 3 ) ], held );

    std::vector< int > options;
    for ( int x = low.low; x < low.low + 8; ++x )
    {
        if ( Has( harmonies[0].notes, x ) )
        {
            options.push_back( x );
        }
    }
    int start = options.empty() ? low.low + 3 : options[ random.Integer( 0, static_cast< int >( options.size() ) ) ];
    std::vector< int > idea = Walk( random, Slice( attacks, 0, n ), harmonies, low, start, -1 );
    std::vector< int > more = Walk( random, Slice( attacks, n, question ), harmonies, low, start, idea.back() );

    // the question: a note of the chord that is not the tonic, near where the melody was
    Harmony const & fourth = harmonies[3];
    int             previous = more.empty() ? idea.back() : more.back();
    int             ask = -1;
    for ( int x = previous - 5; x <= previous + 5; ++x )
    {
        if ( Has( fourth.notes, x ) && Pc( x ) != Pc( tonic ) && low.low <= x && x <= low.high &&
             ( ask < 0 || std::abs( x - previous ) < std::abs( ask - previous ) ) )
        {
            ask = x;
        }
    }
    if ( ask < 0 )
    {
        ask = InRange( ChordTone( previous, fourth.notes ), low );
    }

    size_t             answerStart = question + 1;
    std::vector< int > answer = Relocate( idea, Slice( attacks, 0, n ), Slice( attacks, answerStart, answerStart + n ), harmonies, low, 0 );
    std::vector< int > ending = Cadence( answer.empty() ? ask : answer.back(), Slice( attacks, answerStart + n, attacks.size() ),
                                         harmonies, low, Arrival( tonic, harmonies.back() ) );

    std::vector< int > pitches = idea;
    Append( pitches, more );
    pitches.push_back( ask );
    Append( pitches, answer );
    Append( pitches, ending );
    return Join( attacks, pitches );
}

//! adornar: passing notes. Where the melody leaps a third and there is time, the note in
//! between goes on the off sixteenth just before. It is the variation of the A that repeat
std::vector< Note > Ornament( std::vector< Note > notes, std::vector< Harmony > const & harmonies, int count, ComposerRandom & random )
{
    std::vector< int > places;
    for ( size_t i = 0; i + 1 < notes.size(); ++i )
    {
        int leap = std::abs( notes[i + 1].pitch - notes[i].pitch );
        if ( leap >= 3 && leap <= 4 && notes[i + 1].step - notes[i].step >= 3 && ( notes[i + 1].step - 1 ) % 4 != 0 )
        {
            places.push_back( static_cast< int >( i ) );
        }
    }
    for ( size_t i = 0; i < places.size(); ++i )
    {
        std::swap( places[i], places[ i + random.Integer( 0, static_cast< int >( places.size() - i ) ) ] );
    }
    if ( static_cast< int >( places.size() ) > count )
    {
        places.resize( count );
    }
    std::sort( places.begin(), places.end() );
    for ( int j = static_cast< int >( places.size() ) - 1; j >= 0; --j )
    {
        int             i = places[j];
        Note            a = notes[i], b = notes[i + 1];
        Harmony const & h = At( harmonies, b.step - 1 );
        int             middle = Move( a.pitch, b.pitch > a.pitch ? 1 : -1, h.scale );
        if ( !( std::min( a.pitch, b.pitch ) < middle && middle < std::max( a.pitch, b.pitch ) ) )
        {
            continue;
        }
        notes[i].length = std::max( 1, std::min( a.length, b.step - 1 - a.step ) );
        Note passing;
        passing.step = b.step - 1;
        passing.length = 1;
        passing.pitch = middle;
        notes.insert( notes.begin() + i + 1, passing );
    }
    return notes;
}

// *******************************************************************************************
// hard rules

//! _sonando_al_empezar: the melody note heard on the first beat of each bar (-1: none)
std::vector< int > SoundingAtBarStart( std::vector< Note > const & notes, int bars )
{
    std::vector< int > result;
    for ( int c = 0; c < bars; ++c )
    {
        int t = c * 16, pitch = -1;
        for ( Note const & n: notes )
        {
            if ( ( n.step <= t && t < n.step + n.length ) || ( t <= n.step && n.step < t + 4 ) )
            {
                pitch = n.pitch;
                break;
            }
        }
        result.push_back( pitch );
    }
    return result;
}

//! _paralelas: parallel fifths or octaves between melody and bass, from one bar to the next
bool Parallels( std::vector< Note > const & notes, std::vector< Harmony > const & harmonies )
{
    std::vector< int > sounding = SoundingAtBarStart( notes, static_cast< int >( harmonies.size() ) );
    for ( size_t c = 1; c < harmonies.size(); ++c )
    {
        int m1 = sounding[c - 1], m2 = sounding[c];
        int b1 = harmonies[c - 1].bass, b2 = harmonies[c].bass;
        if ( m1 < 0 || m2 < 0 || m1 == m2 || b1 == b2 )
        {
            continue;
        }
        int i1 = Pc( m1 - b1 ), i2 = Pc( m2 - b2 );
        if ( i1 == i2 && ( i1 == 0 || i1 == 7 ) && ( m2 - m1 ) * ( b2 - b1 ) > 0 )
        {
            return true;
        }
    }
    return false;
}

//! regla_rota: the first hard rule the melody breaks, or nullptr
char const * BrokenRule( std::vector< Note > const & notes, std::vector< Harmony > const & harmonies, Range r )
{
    for ( size_t i = 0; i < notes.size(); ++i )
    {
        Note const &    n = notes[i];
        Harmony const & h = At( harmonies, n.step );
        if ( n.pitch < r.low || n.pitch > r.high )
        {
            return "out of range";
        }
        if ( !Has( h.scale, n.pitch ) )
        {
            return "note out of the scale";
        }
        bool inChord = Has( h.notes, n.pitch );
        if ( Strong( n.step, n.length ) && !inChord )
        {
            return "strong beat without a chord note";
        }
        bool hasBefore = i > 0, hasAfter = i + 1 < notes.size();
        int  before = hasBefore ? notes[i - 1].pitch : 0;
        int  after = hasAfter ? notes[i + 1].pitch : 0;
        if ( !inChord && !( ( hasBefore && std::abs( n.pitch - before ) <= 2 ) || ( hasAfter && std::abs( after - n.pitch ) <= 2 ) ) )
        {
            return "passing note neither reached nor left by step";
        }
        if ( hasBefore )
        {
            int d = n.pitch - before;
            if ( std::abs( d ) > 12 )
            {
                return "leap of more than an octave";
            }
            if ( std::abs( d ) == 6 )
            {
                return "tritone";
            }
            if ( std::abs( d ) == 3 && std::abs( StepsBetween( before, n.pitch, h.scale ) ) == 1 )
            {
                return "augmented second";
            }
            if ( i >= 2 )
            {
                int d0 = before - notes[i - 2].pitch;
                if ( std::abs( d0 ) >= 5 && !( d * d0 < 0 && std::abs( d ) <= 3 ) )
                {
                    return "leap not filled in";
                }
            }
        }
    }
    if ( Parallels( notes, harmonies ) )
    {
        return "parallel fifths or octaves with the bass";
    }
    return nullptr;
}

// *******************************************************************************************
// the critic

//! _banda: 1 inside [low, high]; outside it falls like a bell
double Band( double x, double low, double high, double width )
{
    if ( x >= low && x <= high )
    {
        return 1;
    }
    double d = x < low ? low - x : x - high;
    return std::exp( -( d / width ) * ( d / width ) );
}

//! sorpresa: the information, in bits, of a melodic interval for an ear that expects small
//! ones (the idea of IDyOM, with a very simple model of expectation)
double Surprise( int interval )
{
    static double const total = []()
    {
        double sum = 0;
        for ( int i = -12; i <= 12; ++i )
        {
            sum += std::exp( -std::abs( i ) / 2.2 );
        }
        return sum;
    }();
    int i = std::min( std::abs( interval ), 12 );
    return -std::log2( std::exp( -i / 2.2 ) / total );
}

//! sincopa (Longuet-Higgins and Lee): a note on a weak place of the bar that keeps sounding
//! (or leaves a rest) over a stronger place
double Syncopation( std::vector< Note > const & notes, int bars )
{
    static int const weight[16] = { 0, -4, -3, -4, -2, -4, -3, -4, -1, -4, -3, -4, -2, -4, -3, -4 };
    std::vector< int > attacks;
    for ( Note const & n: notes )
    {
        attacks.push_back( n.step );
    }
    std::sort( attacks.begin(), attacks.end() );
    double total = 0;
    for ( size_t i = 0; i < attacks.size(); ++i )
    {
        int a = attacks[i];
        int next = i + 1 < attacks.size() ? attacks[i + 1] : bars * 16;
        int strongest = -99;
        for ( int p = a + 1; p < next; ++p )
        {
            strongest = std::max( strongest, weight[ p % 16 ] );
        }
        if ( strongest > -99 && strongest > weight[ a % 16 ] )
        {
            total += strongest - weight[ a % 16 ];
        }
    }
    return total / bars;
}

//! _movimiento_contrario: how often melody and bass don't move the same way from bar to bar
double ContraryMotion( std::vector< Note > const & notes, std::vector< Harmony > const & harmonies )
{
    std::vector< int > sounding = SoundingAtBarStart( notes, static_cast< int >( harmonies.size() ) );
    int                good = 0, total = 0;
    for ( size_t c = 1; c < harmonies.size(); ++c )
    {
        int m1 = sounding[c - 1], m2 = sounding[c];
        if ( m1 < 0 || m2 < 0 )
        {
            continue;
        }
        int dm = m2 - m1, db = harmonies[c].bass - harmonies[c - 1].bass;
        if ( dm == 0 && db == 0 )
        {
            continue;
        }
        ++total;
        if ( dm * db <= 0 )
        {
            ++good;
        }
    }
    return total ? static_cast< double >( good ) / total : 1.0;
}

double Mean( std::vector< double > const & values )
{
    double sum = 0;
    for ( double v: values )
    {
        sum += v;
    }
    return values.empty() ? 0 : sum / values.size();
}

//! critico_melodia: from 0 to 1
double MelodyScore( std::vector< Note > const & notes, std::vector< Harmony > const & harmonies, bool sentence )
{
    if ( notes.size() < 3 )
    {
        return 0;
    }
    std::vector< int > intervals;
    int                top = notes[0].pitch, bottom = notes[0].pitch;
    for ( size_t i = 0; i < notes.size(); ++i )
    {
        top = std::max( top, notes[i].pitch );
        bottom = std::min( bottom, notes[i].pitch );
        if ( i > 0 )
        {
            intervals.push_back( notes[i].pitch - notes[i - 1].pitch );
        }
    }
    double n = static_cast< double >( intervals.size() );

    int stepwise = 0, repeated = 0, turns = 0, tops = 0, topBar = -1;
    for ( size_t i = 0; i < intervals.size(); ++i )
    {
        stepwise += std::abs( intervals[i] ) <= 2;
        repeated += intervals[i] == 0;
        if ( i + 1 < intervals.size() && intervals[i] * intervals[i + 1] < 0 )
        {
            ++turns;
        }
    }
    for ( Note const & note: notes )
    {
        if ( note.pitch == top )
        {
            ++tops;
            if ( topBar < 0 )
            {
                topBar = note.step / 16;
            }
        }
    }
    double place = topBar >= 4 && topBar <= 6 ? 1 : ( topBar >= 2 && topBar <= 3 ? .5 : .15 );

    std::vector< double > bits;
    for ( int d: intervals )
    {
        bits.push_back( Surprise( d ) );
    }
    double              mean = Mean( bits );
    std::vector< double > last( bits.end() - std::min< size_t >( 3, bits.size() ), bits.end() );
    double              closing = Mean( last );

    double steps = Band( stepwise / n, .5, .8, .2 );
    double climax = place * ( tops == 1 ? 1 : .4 );
    double range = Band( top - bottom, 8, 15, 4 );
    double contour = Band( turns / ( n - 1 ), .25, .6, .2 );
    double repeats = Band( repeated / n, 0, .25, .15 );
    double sync = sentence ? Band( Syncopation( notes, static_cast< int >( harmonies.size() ) ), 1, 4.5, 1.5 )
                           : Band( Syncopation( notes, static_cast< int >( harmonies.size() ) ), 0, 3, 1.5 );
    double contrary = Band( ContraryMotion( notes, harmonies ), .5, 1, .3 );
    double surprise = Band( mean, 2.6, 3.6, .6 ) * ( closing <= mean + .2 ? 1 : .6 );

    return ( steps + climax + .7 * range + .7 * contour + .5 * repeats + .7 * sync + .6 * contrary + .8 * surprise ) / 6.0;
}

struct Melody
{
    std::vector< Note > notes;
    double              score = 0;
    char const *        broken = nullptr; //!< the hard rule it breaks, when no candidate kept them all
};

//! mejor_melodia: the best scoring melody among those that keep the hard rules
Melody BestMelody( ComposerRandom & random, bool sentence, std::vector< Harmony > const & harmonies, Range r, int tonic, int tries )
{
    Melody best, fallback;
    bool   haveBest = false, haveFallback = false;
    for ( int t = 0; t < tries; ++t )
    {
        std::vector< Note > notes = sentence ? Sentence( random, harmonies, r, tonic ) : Period( random, harmonies, r, tonic );
        double              score = MelodyScore( notes, harmonies, sentence );
        char const *        broken = BrokenRule( notes, harmonies, r );
        if ( broken )
        {
            if ( !haveFallback || score > fallback.score )
            {
                fallback.notes = notes;
                fallback.score = score;
                fallback.broken = broken;
                haveFallback = true;
            }
            continue;
        }
        if ( !haveBest || score > best.score )
        {
            best.notes = notes;
            best.score = score;
            best.broken = nullptr;
            haveBest = true;
        }
    }
    return haveBest ? best : fallback;
}

double FifthsDistance( int a, int b )
{
    int d = Pc( 7 * ( a - b ) );
    return std::min( d, 12 - d ) / 6.0;
}

//! tension_por_compas (like Farbood's model, simplified): how far the chord is from the
//! tonic, how high the melody goes and how many notes it has
std::vector< double > Tension( std::vector< Harmony > const & harmonies, std::vector< Note > const & notes, int tonic )
{
    std::vector< std::vector< int > > perBar( harmonies.size() );
    int                               low = 60, high = 60;
    for ( size_t i = 0; i < notes.size(); ++i )
    {
        perBar[ std::min( notes[i].step / 16, static_cast< int >( harmonies.size() ) - 1 ) ].push_back( notes[i].pitch );
        low = i == 0 ? notes[i].pitch : std::min( low, notes[i].pitch );
        high = i == 0 ? notes[i].pitch : std::max( high, notes[i].pitch );
    }
    size_t densest = 1;
    for ( std::vector< int > const & bar: perBar )
    {
        densest = std::max( densest, bar.size() );
    }
    int minor = 0;
    for ( int i: composerMinorScale )
    {
        minor |= Bit( tonic + i );
    }
    std::vector< double > result;
    for ( size_t c = 0; c < harmonies.size(); ++c )
    {
        Harmony const & h = harmonies[c];
        double harmonic = FifthsDistance( h.root, tonic ) + ( h.size == 4 ? .2 : 0 ) + ( ( h.notes & ~minor ) ? .2 : 0 );
        double height = 0;
        if ( !perBar[c].empty() && high > low )
        {
            double sum = 0;
            for ( int p: perBar[c] )
            {
                sum += p;
            }
            height = ( sum / perBar[c].size() - low ) / ( high - low );
        }
        result.push_back( .45 * std::min( harmonic, 1.0 ) + .35 * height + .2 * perBar[c].size() / static_cast< double >( densest ) );
    }
    return result;
}

double Correlation( std::vector< double > const & a, std::vector< double > const & b )
{
    double ma = Mean( a ), mb = Mean( b ), sa = 0, sb = 0, sab = 0;
    for ( size_t i = 0; i < a.size() && i < b.size(); ++i )
    {
        sa += ( a[i] - ma ) * ( a[i] - ma );
        sb += ( b[i] - mb ) * ( b[i] - mb );
        sab += ( a[i] - ma ) * ( b[i] - mb );
    }
    if ( sa <= 0 || sb <= 0 )
    {
        return 0;
    }
    return sab / std::sqrt( sa * sb );
}

//! a bar for the repetition count: its chord and the rhythm and contour of its melody
struct BarPrint
{
    int                               label;
    std::set< std::pair< int, int > > shape;
};

void AddPrints( std::vector< BarPrint > & prints, std::vector< Harmony > const & harmonies, std::vector< Note > const & notes )
{
    std::vector< std::vector< Note > > perBar( harmonies.size() );
    for ( Note const & n: notes )
    {
        perBar[ std::min( n.step / 16, static_cast< int >( harmonies.size() ) - 1 ) ].push_back( n );
    }
    for ( size_t c = 0; c < harmonies.size(); ++c )
    {
        BarPrint p;
        p.label = harmonies[c].label;
        int first = perBar[c].empty() ? 0 : perBar[c][0].pitch;
        for ( Note const & n: perBar[c] )
        {
            p.shape.insert( std::make_pair( n.step % 16, n.pitch - first ) );
        }
        prints.push_back( p );
    }
}

//! repeticion: the share of pairs of bars of the loop that are very much alike
double Repetition( std::vector< BarPrint > const & prints )
{
    int pairs = 0, alike = 0;
    for ( size_t i = 0; i < prints.size(); ++i )
    {
        for ( size_t j = i + 1; j < prints.size(); ++j )
        {
            size_t shared = 0;
            for ( std::pair< int, int > const & s: prints[i].shape )
            {
                shared += prints[j].shape.count( s );
            }
            size_t all = prints[i].shape.size() + prints[j].shape.size() - shared;
            double melody = all ? static_cast< double >( shared ) / all : 1.0;
            ++pairs;
            if ( .4 * ( prints[i].label == prints[j].label ) + .6 * melody >= .75 )
            {
                ++alike;
            }
        }
    }
    return pairs ? static_cast< double >( alike ) / pairs : 0;
}

struct Candidate
{
    std::vector< int >     a, b; //!< the chords of the A and B phrases, one per bar
    std::vector< Harmony > ha, hb;
    Melody                 ma, mb;
    double                 score = 0;
};

//! critico_cancion: from 0 to 1
double SongScore( Candidate const & c, Chain const & chain, int tonic )
{
    // voices: the chords move little, but something
    std::vector< int > chordNotes;
    for ( Harmony const & h: c.ha )
    {
        chordNotes.push_back( h.notes );
    }
    for ( Harmony const & h: c.hb )
    {
        chordNotes.push_back( h.notes );
    }
    std::vector< std::vector< int > > voices = VoiceChords( chordNotes );
    std::vector< double >             moves;
    for ( size_t i = 1; i < voices.size(); ++i )
    {
        if ( voices[i] != voices[i - 1] )
        {
            moves.push_back( VoiceDistance( voices[i - 1], voices[i] ) );
        }
    }
    double voicesScore = moves.empty() ? .5 : Band( Mean( moves ), 1, 5, 2.5 );

    // film colour and harmonic surprise, from the chord changes inside each phrase
    int                   single = 0, twice = 0, changes = 0;
    std::vector< double > bits;
    std::vector< int > const * phrases[2] = { &c.a, &c.b };
    for ( std::vector< int > const * phrase: phrases )
    {
        for ( size_t i = 1; i < phrase->size(); ++i )
        {
            int from = ( *phrase )[i - 1], to = ( *phrase )[i];
            if ( from == to )
            {
                continue;
            }
            ++changes;
            std::string relation = Relation( MakeTriad( chain.intervals[from], chain.qualities[from] ),
                                             MakeTriad( chain.intervals[to], chain.qualities[to] ) );
            if ( relation.size() == 1 && relation != "=" )
            {
                ++single;
            }
            else if ( relation.size() == 2 )
            {
                ++twice;
            }
            double p = chain.Probability( from, to );
            bits.push_back( p > 0 ? -std::log2( p ) : 6.0 );
        }
    }
    double cinema = changes ? ( single + .5 * twice ) / changes : 0;
    double harmonicSurprise = bits.empty() ? .5 : Band( Mean( bits ), 1, 2.8, .8 );

    double melody = ( 2 * c.ma.score + c.mb.score ) / 3;
    if ( c.ma.broken || c.mb.broken )
    {
        melody *= .5;
    }

    static double const        goalValues[8] = { .2, .3, .4, .5, .7, .85, .6, .25 };
    std::vector< double > const goal( goalValues, goalValues + 8 );
    double tension = ( Correlation( Tension( c.ha, c.ma.notes, tonic ), goal ) + Correlation( Tension( c.hb, c.mb.notes, tonic ), goal ) + 2 ) / 4;

    std::vector< BarPrint > prints;
    AddPrints( prints, c.ha, c.ma.notes );
    AddPrints( prints, c.ha, c.ma.notes );
    AddPrints( prints, c.hb, c.mb.notes );
    AddPrints( prints, c.ha, c.ma.notes );
    double repetition = Band( Repetition( prints ), .05, .2, .06 );

    return .35 * melody + .2 * tension + .15 * repetition + .1 * voicesScore + .1 * cinema + .1 * harmonicSurprise;
}

// *******************************************************************************************
// figures written by hand

struct BassHit
{
    int   step, interval, length;
    float velocity;
};

struct ChordHit
{
    int   step, length;
    float velocity;
};

std::vector< std::vector< BassHit > > const & BassFigures()
{
    static std::vector< std::vector< BassHit > > const figures = []()
    {
        std::vector< std::vector< BassHit > > f( 4 );
        // house jumps; jumps with a fifth; octaves in eighths; a pulse of sixteenths
        f[0] = { { 2, 0, 2, 1 }, { 6, 0, 1, .85f }, { 7, 12, 1, .7f }, { 10, 0, 2, 1 }, { 13, 7, 1, .65f }, { 14, 12, 2, .85f } };
        f[1] = { { 2, 0, 2, 1 }, { 4, 12, 1, .6f }, { 6, 0, 2, .9f }, { 9, 7, 1, .7f }, { 10, 0, 2, 1 }, { 14, 12, 1, .85f }, { 15, 7, 1, .6f } };
        for ( int s = 0; s < 16; s += 2 )
        {
            BassHit h = { s, ( s / 2 ) % 2 ? 12 : 0, 1, s % 4 == 0 ? .9f : .75f };
            f[2].push_back( h );
        }
        for ( int s = 0; s < 16; ++s )
        {
            BassHit h = { s, 0, 1, s % 4 == 0 ? .95f : .6f };
            f[3].push_back( h );
        }
        return f;
    }();
    return figures;
}

std::vector< ChordHit > EuclidChords( int hits )
{
    std::vector< int >      positions = Euclid( hits );
    std::vector< ChordHit > figure;
    for ( size_t i = 0; i < positions.size(); ++i )
    {
        int      next = i + 1 < positions.size() ? positions[i + 1] : 16 + positions[0];
        ChordHit h = { positions[i], std::max( 1, std::min( next - positions[i], 3 ) ), positions[i] % 4 == 0 ? 1.f : .85f };
        figure.push_back( h );
    }
    return figure;
}

//! the rhythms of the chords in the A; the intro and the B hold them a whole bar
std::vector< std::vector< ChordHit > > const & ChordFigures()
{
    static std::vector< std::vector< ChordHit > > const figures = []()
    {
        std::vector< std::vector< ChordHit > > f( 3 );
        // house syncopation; off beats; two per bar; then three euclidean ones
        f[0] = { { 0, 3, 1 }, { 3, 2, .8f }, { 6, 3, .9f }, { 10, 2, .8f }, { 12, 3, .95f } };
        f[1] = { { 2, 1, .9f }, { 6, 1, .85f }, { 10, 1, .9f }, { 14, 1, .85f } };
        f[2] = { { 0, 7, .9f }, { 8, 7, .85f } };
        f.push_back( EuclidChords( 6 ) );
        f.push_back( EuclidChords( 5 ) );
        f.push_back( EuclidChords( 7 ) );
        return f;
    }();
    return figures;
}

//! which note of the chord the arpeggio plays on each sixteenth (an octave up)
std::vector< std::vector< int > > const & ArpOrders()
{
    static std::vector< std::vector< int > > const orders = { { 0, 2, 1, 3, 0, 2, 3, 1 }, { 0, 1, 2, 3 }, { 0, 1, 2, 3, 2, 1 }, { 0, 3, 2, 3, 1, 3, 2, 3 } };
    return orders;
}

//! on which sixteenths the arpeggio plays
std::vector< std::vector< int > > const & ArpMasks()
{
    static std::vector< std::vector< int > > const masks = []()
    {
        std::vector< std::vector< int > > m;
        std::vector< int >                all;
        for ( int s = 0; s < 16; ++s )
        {
            all.push_back( s );
        }
        m.push_back( all );
        m.push_back( Euclid( 12 ) );
        m.push_back( Euclid( 11 ) );
        m.push_back( Euclid( 9 ) );
        return m;
    }();
    return masks;
}

std::vector< int > WithoutOpenHats( std::vector< int > const & steps )
{
    std::vector< int > result;
    for ( int s: steps )
    {
        if ( s % 4 != 2 )
        {
            result.push_back( s );
        }
    }
    return result;
}

//! closed hi-hats; the open ones always go between the beats (2, 6, 10, 14)
std::vector< std::vector< int > > const & HatFigures()
{
    static std::vector< std::vector< int > > const figures = []()
    {
        std::vector< std::vector< int > > f;
        f.push_back( { 1, 3, 5, 7, 9, 11, 13, 15 } );
        f.push_back( WithoutOpenHats( Euclid( 12 ) ) );
        f.push_back( WithoutOpenHats( Euclid( 10, 16, 1 ) ) );
        return f;
    }();
    return figures;
}

// *******************************************************************************************
// the form: an energy curve decides which layers play (the subtractive arrangement of house)

enum ComposerLayer
{
    LayerChords = 1 << 0,
    LayerOpenHat = 1 << 1,
    LayerKick = 1 << 2,
    LayerClap = 1 << 3,
    LayerBass = 1 << 4,
    LayerHat = 1 << 5,
    LayerMelody = 1 << 6,
    LayerArp = 1 << 7,
    LayerPercussion = 1 << 8,
    LayerDouble = 1 << 9 //!< the melody doubled an octave down
};

enum ComposerSectionType { TypeIntro, TypeA, TypeB };

struct LayerCost
{
    int    layer;
    double cost;
};

//! capas_con_energia: the layers come in this order until the energy is spent
int Layers( int type, double energy )
{
    static LayerCost const intro[] = { { LayerChords, .1 }, { LayerOpenHat, .1 }, { LayerKick, .2 },
                                       { LayerClap, .1 },   { LayerBass, .1 },    { LayerHat, .05 } };
    static LayerCost const a[] = { { LayerChords, .1 }, { LayerKick, .15 }, { LayerBass, .15 }, { LayerOpenHat, .05 },
                                   { LayerClap, .1 },   { LayerMelody, .1 }, { LayerHat, .05 }, { LayerArp, .15 },
                                   { LayerPercussion, .1 }, { LayerDouble, .05 } };
    static LayerCost const b[] = { { LayerChords, .1 }, { LayerMelody, .1 }, { LayerOpenHat, .1 }, { LayerArp, .15 },
                                   { LayerClap, .1 },   { LayerHat, .05 },   { LayerKick, .2 },    { LayerBass, .2 } };
    LayerCost const * list = type == TypeIntro ? intro : ( type == TypeA ? a : b );
    int count = type == TypeIntro ? 6 : ( type == TypeA ? 10 : 8 );
    int    active = 0;
    double spent = 0;
    for ( int i = 0; i < count; ++i )
    {
        spent += list[i].cost;
        if ( spent > energy + 1E-6 )
        {
            break;
        }
        active |= list[i].layer;
    }
    return active;
}

struct Section
{
    char const * name;
    int          type;
    bool         usesB;       //!< its chords are those of the B phrase
    double       energyStart; //!< from 0 to 1
    double       energyEnd;
};

//! FORMA: intro, A, A', B, A''; eight bars each. After the last A it loops back to the first
Section const composerForm[5] = { { "intro", TypeIntro, false, .2, .6 },
                                  { "A", TypeA, false, .75, .75 },
                                  { "A2", TypeA, false, .9, .9 },
                                  { "B", TypeB, true, .35, .6 },
                                  { "A3", TypeA, false, 1, 1 } };
int const composerSectionBars = 8;

//! energia_del_compas: it changes every two bars
double Energy( Section const & s, int bar )
{
    int pairs = composerSectionBars / 2;
    return s.energyStart + ( s.energyEnd - s.energyStart ) * ( bar / 2 ) / ( pairs - 1 );
}

// *******************************************************************************************
// writing the song

struct Arrangement
{
    int                 tonic = 0;
    float               bpm = 120, swing = 0;
    Candidate const *   chosen = nullptr;
    std::vector< Note > ornamented;
    int                 bassA = 0, bassA3 = 1, chords = 0, arp = 0, mask = 0, hats = 0;
    std::vector< int >  percussion;
};

void AddEvent( eSynthSong & song, int step, int track, int length, float velocity, int note1 = -1, int note2 = -1 )
{
    eSynthEvent e;
    e.step = step;
    e.track = track;
    e.length = length;
    e.velocity = velocity;
    if ( note1 >= 0 )
    {
        e.notes[e.count++] = note1;
    }
    if ( note2 >= 0 )
    {
        e.notes[e.count++] = note2;
    }
    song.events.push_back( e );
}

void AddChord( eSynthSong & song, int step, int length, float velocity, std::vector< int > const & voice )
{
    eSynthEvent e;
    e.step = step;
    e.track = eSynthEvent::Chord;
    e.length = length;
    e.velocity = velocity;
    for ( size_t i = 0; i < voice.size() && i < 4; ++i )
    {
        e.notes[e.count++] = voice[i];
    }
    song.events.push_back( e );
}

//! _escribir: an intro of eight bars that opens up little by little, then A A' B A'', which repeats
eSynthSong Write( Arrangement const & s, Chain const & chain )
{
    Candidate const & c = *s.chosen;
    int const         sections = 5;
    int const         bars = sections * composerSectionBars;

    eSynthSong song;
    song.bpm = s.bpm;
    song.swing = s.swing;
    song.steps = bars * 16;
    song.loopStart = composerSectionBars * 16;

    // the plan of every bar: section, chord and layers
    struct Bar
    {
        int     section, type, index, layers;
        Harmony harmony;
    };
    std::vector< Bar > plan;
    std::vector< int > chordNotes;
    for ( int si = 0; si < sections; ++si )
    {
        Section const & section = composerForm[si];
        for ( int i = 0; i < composerSectionBars; ++i )
        {
            Bar b;
            b.section = si;
            b.type = section.type;
            b.index = i;
            b.layers = Layers( section.type, Energy( section, i ) );
            b.harmony = MakeHarmony( s.tonic, chain, ( section.usesB ? c.b : c.a )[i] );
            plan.push_back( b );
            chordNotes.push_back( b.harmony.notes );
        }
    }
    std::vector< std::vector< int > > voices = VoiceChords( chordNotes );

    // filter sweeps, risers, cymbals and the melody, section by section
    for ( int si = 0; si < sections; ++si )
    {
        int                         base = si * composerSectionBars * 16;
        Section const &             section = composerForm[si];
        std::vector< Note > const * melody = nullptr;
        if ( section.type == TypeIntro )
        {
            AddEvent( song, base, eSynthEvent::Filter, 0, .12f );
            AddEvent( song, base, eSynthEvent::Filter, composerSectionBars * 16, 1 );
            AddEvent( song, base + ( composerSectionBars - 1 ) * 16, eSynthEvent::Riser, 16, .6f );
        }
        else if ( section.type == TypeB )
        {
            AddEvent( song, base, eSynthEvent::Filter, 16, .35f );
            AddEvent( song, base + 4 * 16, eSynthEvent::Filter, 4 * 16, 1 );
            AddEvent( song, base + ( composerSectionBars - 2 ) * 16, eSynthEvent::Riser, 32, .9f );
            melody = &c.mb.notes;
        }
        else
        {
            AddEvent( song, base, eSynthEvent::Crash, 1, si == 1 ? .8f : ( si == 2 ? .55f : 1.f ) );
            melody = si == 1 ? &c.ma.notes : &s.ornamented;
        }
        if ( !melody )
        {
            continue;
        }
        for ( Note const & n: *melody )
        {
            Bar const & bar = plan[ si * composerSectionBars + std::min( n.step / 16, composerSectionBars - 1 ) ];
            if ( !( bar.layers & LayerMelody ) )
            {
                continue;
            }
            float velocity = ( Strong( n.step, n.length ) ? .85f : .65f ) * ( section.type == TypeB ? .85f : 1.f );
            AddEvent( song, base + n.step, eSynthEvent::Lead, n.length, velocity, n.pitch,
                      ( bar.layers & LayerDouble ) ? n.pitch - 12 : -1 );
        }
    }

    // drums, bass, chords and arpeggio, bar by bar
    for ( int ci = 0; ci < bars; ++ci )
    {
        Bar const &                b = plan[ci];
        int                        base = ci * 16;
        int                        layers = b.layers;
        std::vector< int > const & voice = voices[ci];
        bool                       last = b.index == composerSectionBars - 1;
        bool                       buildUp = b.type == TypeB && b.index >= composerSectionBars - 2;
        bool                       fill = last && !buildUp;

        // kick on every beat; at the end of a section it leaves room for the fill
        if ( layers & LayerKick )
        {
            for ( int beat = 0; beat < 4; ++beat )
            {
                if ( !( fill && beat == 3 ) )
                {
                    AddEvent( song, base + beat * 4, eSynthEvent::Kick, 1, 1 );
                }
            }
        }

        // clap on two and four with a roll at the end; at the end of the B, the build-up:
        // quarters, eighths and sixteenths louder and louder, then a gap before it all comes back
        if ( buildUp )
        {
            if ( !last )
            {
                for ( int j = 0; j < 4; ++j )
                {
                    AddEvent( song, base + 4 * j, eSynthEvent::Clap, 1, .4f + .05f * j );
                }
            }
            else
            {
                for ( int j = 0; j < 4; ++j )
                {
                    AddEvent( song, base + 2 * j, eSynthEvent::Clap, 1, .55f + .04f * j );
                }
                for ( int j = 0; j < 6; ++j )
                {
                    AddEvent( song, base + 8 + j, eSynthEvent::Clap, 1, .7f + .05f * j );
                }
            }
        }
        else if ( layers & LayerClap )
        {
            AddEvent( song, base + 4, eSynthEvent::Clap, 1, .9f );
            if ( fill )
            {
                static float const roll[4] = { .45f, .6f, .75f, .95f };
                for ( int j = 0; j < 4; ++j )
                {
                    AddEvent( song, base + 12 + j, eSynthEvent::Clap, 1, roll[j] );
                }
            }
            else
            {
                AddEvent( song, base + 12, eSynthEvent::Clap, 1, .9f );
            }
        }

        // percussion: soft claps on a euclidean rhythm
        if ( ( layers & LayerPercussion ) && !buildUp )
        {
            for ( int step: s.percussion )
            {
                if ( !( fill && step >= 12 ) )
                {
                    AddEvent( song, base + step, eSynthEvent::Clap, 1, .28f );
                }
            }
        }

        // open hats between the beats; closed ones with the figure of the seed
        if ( layers & LayerOpenHat )
        {
            for ( int step = 2; step < 16; step += 4 )
            {
                if ( !( buildUp && last && step == 14 ) )
                {
                    AddEvent( song, base + step, eSynthEvent::HatOpen, 1, .7f );
                }
            }
        }
        if ( layers & LayerHat )
        {
            for ( int step: HatFigures()[ s.hats ] )
            {
                AddEvent( song, base + step, eSynthEvent::HatClosed, 1, step % 2 == 0 ? .34f : .26f );
            }
        }

        // bass; if the chord changes in the next bar, the last note comes a semitone from it
        if ( layers & LayerBass )
        {
            std::vector< BassHit > const & figure = BassFigures()[ b.section == 4 ? s.bassA3 : s.bassA ];
            Bar const &                    next = plan[ ci + 1 < bars ? ci + 1 : composerSectionBars ];
            bool changes = next.harmony.root != b.harmony.root && ( next.layers & LayerBass );
            for ( size_t j = 0; j < figure.size(); ++j )
            {
                int pitch = b.harmony.bass + figure[j].interval;
                if ( changes && j + 1 == figure.size() && figure[j].step >= 12 )
                {
                    int target = next.harmony.bass;
                    pitch = target > pitch ? target - 1 : target + 1;
                }
                AddEvent( song, base + figure[j].step, eSynthEvent::Bass, figure[j].length, figure[j].velocity, pitch );
            }
        }

        // chords: held in the intro and in the B, with a rhythm in the A
        if ( layers & LayerChords )
        {
            if ( b.type == TypeA )
            {
                for ( ChordHit const & h: ChordFigures()[ s.chords ] )
                {
                    AddChord( song, base + h.step, h.length, h.velocity, voice );
                }
            }
            else
            {
                AddChord( song, base, 16, b.type == TypeIntro ? .64f : .56f, voice );
            }
        }

        // arpeggio (heard according to the intensity of the round)
        if ( layers & LayerArp )
        {
            std::vector< int > const & order = ArpOrders()[ s.arp ];
            for ( int step: ArpMasks()[ s.mask ] )
            {
                int note = voice[ order[ step % order.size() ] % voice.size() ] + 12;
                AddEvent( song, base + step, eSynthEvent::Arp, 1, step % 4 == 0 ? .8f : .55f, note );
            }
        }
    }

    return song;
}
} // namespace

eComposition eCompose( unsigned int seed, eComposerOptions const & options, eComposerProfile const & profile )
{
    eComposition result;

    // everything that does not depend on the candidate comes from this stream
    ComposerRandom figures( ComposerStream( seed, 7919 ) );
    int            keyDraw = figures.Integer( 0, 12 );
    Arrangement    arrangement;
    arrangement.tonic = options.key >= 0 ? options.key % 12 : keyDraw;
    arrangement.bpm = options.bpm > 0 ? options.bpm : ProfileTempo( profile );
    arrangement.bassA = figures.Integer( 0, 4 );
    arrangement.bassA3 = ( arrangement.bassA + 1 + figures.Integer( 0, 3 ) ) % 4;
    arrangement.chords = figures.Integer( 0, static_cast< int >( ChordFigures().size() ) );
    arrangement.arp = figures.Integer( 0, static_cast< int >( ArpOrders().size() ) );
    arrangement.mask = figures.Integer( 0, static_cast< int >( ArpMasks().size() ) );
    arrangement.hats = figures.Integer( 0, static_cast< int >( HatFigures().size() ) );
    int hits = figures.Integer( 3, 6 );
    for ( int step: Euclid( hits, 16, figures.Integer( 0, 16 ) ) )
    {
        if ( step != 4 && step != 5 && step != 6 && step != 12 && step != 13 && step != 14 )
        {
            arrangement.percussion.push_back( step );
        }
    }
    static float const swings[5] = { .06f, .08f, .1f, .12f, .14f };
    float              swingDraw = swings[ figures.Integer( 0, 5 ) ];
    arrangement.swing = options.swing >= 0 ? options.swing : swingDraw;

    int   tonic = arrangement.tonic;
    Chain chain = BuildChain( profile, options.minorOnly, options.adventure, options.cinema );
    int   start = chain.labels.empty() ? -1 : StartChord( profile, chain );
    if ( start < 0 )
    {
        result.song = eSynthSong::Default();
        result.summary = "the style profile has no chord changes; playing the built-in song";
        return result;
    }
    std::vector< double > lengthWeights;
    for ( int i = 0; i < 3; ++i )
    {
        lengthWeights.push_back( static_cast< double >( profile.bars[i] ) );
    }
    if ( lengthWeights[0] + lengthWeights[1] + lengthWeights[2] <= 0 )
    {
        lengthWeights[0] = 1;
        lengthWeights[1] = 2;
        lengthWeights[2] = 1;
    }
    Range range = MelodyRange( tonic );

    // the critic: several candidate songs, the best one stays
    int       candidates = std::max( 1, options.candidates );
    Candidate best;
    bool      haveBest = false;
    for ( int j = 0; j < candidates; ++j )
    {
        ComposerRandom random( ComposerStream( seed, j ) );
        Candidate      c;
        if ( !Phrase( random, chain, start, start, lengthWeights, c.a ) )
        {
            continue;
        }
        int fromB = chain.next[start].empty() ? start : chain.Pick( random, start );
        if ( !Phrase( random, chain, fromB, start, lengthWeights, c.b ) )
        {
            continue;
        }
        c.ha = MakeHarmonies( tonic, chain, c.a );
        c.hb = MakeHarmonies( tonic, chain, c.b );
        c.ma = BestMelody( random, true, c.ha, range, tonic, 60 );
        c.mb = BestMelody( random, false, c.hb, range, tonic, 60 );
        c.score = SongScore( c, chain, tonic );
        if ( !haveBest || c.score > best.score )
        {
            best = c;
            haveBest = true;
        }
    }
    if ( !haveBest )
    {
        result.song = eSynthSong::Default();
        result.summary = "no phrase could be made with the style profile; playing the built-in song";
        return result;
    }

    ComposerRandom ornaments( ComposerStream( seed, 4242 ) );
    arrangement.chosen = &best;
    arrangement.ornamented = Ornament( best.ma.notes, best.ha, 4, ornaments );
    result.song = Write( arrangement, chain );
    result.score = static_cast< float >( best.score );

    std::ostringstream summary;
    summary << composerNoteNames[tonic] << " minor, " << arrangement.bpm << " BPM, swing " << std::fixed << std::setprecision( 2 )
            << arrangement.swing << ", A:";
    for ( int label: best.a )
    {
        summary << ' ' << chain.Name( label, tonic );
    }
    summary << ", B:";
    for ( int label: best.b )
    {
        summary << ' ' << chain.Name( label, tonic );
    }
    summary << ", critic " << best.score << " (best of " << candidates << ")";
    if ( best.ma.broken || best.mb.broken )
    {
        summary << ", a melody breaks a rule: " << ( best.ma.broken ? best.ma.broken : best.mb.broken );
    }
    result.summary = summary.str();
    return result;
}
