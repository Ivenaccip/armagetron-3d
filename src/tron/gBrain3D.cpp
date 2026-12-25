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

#include "gBrain3D.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------------------------------
// the network
// ---------------------------------------------------------------------------------------

namespace
{
    bool sg_ReadInt( std::FILE * f, int32_t & value )
    {
        unsigned char bytes[4];
        if ( std::fread( bytes, 1, 4, f ) != 4 )
        {
            return false;
        }
        value = static_cast< int32_t >( uint32_t( bytes[0] ) | ( uint32_t( bytes[1] ) << 8 ) |
                                        ( uint32_t( bytes[2] ) << 16 ) | ( uint32_t( bytes[3] ) << 24 ) );
        return true;
    }

    bool sg_ReadFloats( std::FILE * f, std::vector< float > & values, int count )
    {
        values.resize( count );
        for ( int i = 0; i < count; ++i )
        {
            int32_t bits;
            if ( !sg_ReadInt( f, bits ) )
            {
                return false;
            }
            float value;
            std::memcpy( &value, &bits, sizeof( value ) );
            if ( !std::isfinite( value ) )
            {
                return false;
            }
            values[i] = value;
        }
        return true;
    }
}

bool gBrainNet3D::Load( char const * path, std::string & error )
{
    layers_.clear();
    std::FILE * f = std::fopen( path, "rb" );
    if ( !f )
    {
        error = std::string( "cannot open " ) + path;
        return false;
    }

    std::vector< Layer > layers;
    int32_t version = 0, inputs = 0, actions = 0, activation = 0, count = 0;
    char magic[4];
    bool ok = std::fread( magic, 1, 4, f ) == 4 && std::memcmp( magic, "B3D1", 4 ) == 0;
    if ( !ok )
    {
        error = "not a 3D bot network (B3D1)";
    }
    ok = ok && sg_ReadInt( f, version ) && sg_ReadInt( f, inputs ) && sg_ReadInt( f, actions ) &&
         sg_ReadInt( f, activation ) && sg_ReadInt( f, count );
    if ( ok && ( version != 1 || inputs <= 0 || inputs > 100000 || actions <= 0 || actions > 1000 ||
                 ( activation != 1 && activation != 2 ) || count <= 0 || count > 16 ) )
    {
        ok = false;
        error = "unsupported header";
    }

    int expected = inputs;
    for ( int i = 0; ok && i < count; ++i )
    {
        Layer layer;
        int32_t outputs = 0, layerInputs = 0;
        ok = sg_ReadInt( f, outputs ) && sg_ReadInt( f, layerInputs );
        if ( ok && ( layerInputs != expected || outputs <= 0 || outputs > 100000 ) )
        {
            ok = false;
            error = "layer sizes do not chain";
            break;
        }
        layer.outputs = outputs;
        layer.inputs = layerInputs;
        ok = ok && sg_ReadFloats( f, layer.weights, outputs * layerInputs ) &&
             sg_ReadFloats( f, layer.biases, outputs );
        expected = outputs;
        layers.push_back( layer );
    }
    if ( ok && expected != actions )
    {
        ok = false;
        error = "the last layer does not give one score per action";
    }
    if ( ok && std::fgetc( f ) != EOF )
    {
        ok = false;
        error = "extra data at the end";
    }
    if ( !ok && error.empty() )
    {
        error = "file cut short or damaged";
    }
    std::fclose( f );
    if ( !ok )
    {
        return false;
    }

    layers_ = layers;
    inputs_ = inputs;
    actions_ = actions;
    activation_ = activation;
    return true;
}

int gBrainNet3D::Parameters() const
{
    int total = 0;
    for ( Layer const & layer : layers_ )
    {
        total += layer.outputs * ( layer.inputs + 1 );
    }
    return total;
}

void gBrainNet3D::Scores( float const * observation, std::vector< float > & scores ) const
{
    a_.assign( observation, observation + inputs_ );
    for ( size_t l = 0; l < layers_.size(); ++l )
    {
        Layer const & layer = layers_[l];
        bool last = l + 1 == layers_.size();
        b_.resize( layer.outputs );
        for ( int o = 0; o < layer.outputs; ++o )
        {
            float const * w = &layer.weights[ size_t( o ) * layer.inputs ];
            float sum = layer.biases[o];
            for ( int i = 0; i < layer.inputs; ++i )
            {
                sum += w[i] * a_[i];
            }
            if ( !last )
            {
                sum = activation_ == 1 ? std::tanh( sum ) : ( sum > 0 ? sum : 0 );
            }
            b_[o] = sum;
        }
        a_.swap( b_ );
    }
    scores = a_;
}

int gBrainNet3D::Decide( float const * observation, float temperature, float error,
                         float random1, float random2, float random3, bool const * allowed ) const
{
    if ( !Loaded() )
    {
        return 0;
    }

    int count = actions_;
    if ( allowed )
    {
        count = 0;
        for ( int i = 0; i < actions_; ++i )
        {
            count += allowed[i] ? 1 : 0;
        }
        if ( count == 0 )
        {
            allowed = nullptr;
            count = actions_;
        }
    }
    auto isAllowed = [&]( int i ){ return !allowed || allowed[i]; };

    // a mistake on purpose: any (allowed) action
    if ( error > 0 && random1 < error )
    {
        int pick = int( random2 * count );
        pick = pick < 0 ? 0 : ( pick >= count ? count - 1 : pick );
        for ( int i = 0; i < actions_; ++i )
        {
            if ( isAllowed( i ) && pick-- == 0 )
            {
                return i;
            }
        }
        return 0;
    }

    std::vector< float > scores;
    Scores( observation, scores );
    int best = -1;
    for ( int i = 0; i < actions_; ++i )
    {
        if ( isAllowed( i ) && ( best < 0 || scores[i] > scores[best] ) )
        {
            best = i;
        }
    }
    if ( temperature <= 0 )
    {
        return best;
    }

    // draw from the probabilities, as PPO does (temperature 1), or flatter / sharper
    double total = 0;
    std::vector< double > weights( actions_ );
    for ( int i = 0; i < actions_; ++i )
    {
        weights[i] = isAllowed( i ) ? std::exp( double( scores[i] - scores[best] ) / temperature ) : 0;
        total += weights[i];
    }
    double pick = double( random3 ) * total;
    for ( int i = 0; i < actions_; ++i )
    {
        pick -= weights[i];
        if ( pick < 0 )
        {
            return i;
        }
    }
    return best;
}

#ifndef GBRAIN3D_STANDALONE

// ---------------------------------------------------------------------------------------
// the network in the game
// ---------------------------------------------------------------------------------------

#include "gCycle.h"
#include "gObserve.h"
#include "tConfiguration.h"
#include "tConsole.h"
#include "tDirectories.h"
#include "tString.h"

namespace
{
    // 1: the AI bots are driven by the trained network; 0: the classic AI; 2: the classic AI,
    // with the network taking over in tight spots
    // (on Android the default is the classic AI). Also in the game settings menu, so it is saved.
#ifdef __ANDROID__
    int sg_brain3D = 0;
#else
    int sg_brain3D = 1;
#endif
    tConfItem< int > sg_brain3DConf( "AI_BRAIN_3D", sg_brain3D );

    // the hybrid (AI_BRAIN_3D 2): the network takes the cycle when the wall straight ahead or
    // the nearest enemy is less than this many seconds away (0: never), keeps it while they stay
    // within twice that, and for HOLD seconds more (a cut is several decisions in a row)
    REAL sg_brainTrigger3D = 1;
    tSettingItem< REAL > sg_brainTrigger3DConf( "AI_BRAIN_TRIGGER_3D", sg_brainTrigger3D );

    REAL sg_brainHold3D = 1;
    tSettingItem< REAL > sg_brainHold3DConf( "AI_BRAIN_HOLD_3D", sg_brainHold3D );

    // the shield: the network may not turn, go on or brake into a wall or the void closer than
    // this many seconds at its speed (0: off, as it was trained); in a dead end it does as it likes
    REAL sg_brainShield3D = 0;
    tSettingItem< REAL > sg_brainShield3DConf( "AI_BRAIN_SHIELD_3D", sg_brainShield3D );

    // the network file: a path, or a name looked for in the user's var directory and then in
    // the game data (where bots/bot3d.bin comes with the game)
    tString sg_brainFile3D( "bots/bot3d.bin" );
    tSettingItem< tString > sg_brainFile3DConf( "AI_BRAIN_FILE_3D", sg_brainFile3D );

    // difficulty knobs: 1 and 0 play as when evaluated; temperature 0 always takes the best
    REAL sg_brainTemperature3D = 1;
    tSettingItem< REAL > sg_brainTemperature3DConf( "AI_BRAIN_TEMPERATURE_3D", sg_brainTemperature3D );

    REAL sg_brainError3D = 0;
    tSettingItem< REAL > sg_brainError3DConf( "AI_BRAIN_ERROR_3D", sg_brainError3D );

    // game seconds between two decisions; the network learned with 0.1 (TRAIN_STEP)
    REAL sg_brainStep3D = .1;
    tSettingItem< REAL > sg_brainStep3DConf( "AI_BRAIN_STEP_3D", sg_brainStep3D );

    gBrainNet3D sg_net;
    bool sg_tried = false;
    tString sg_triedFile;  // the file of the last load attempt (to try again when it changes)

    void sg_LoadIfNeeded()
    {
        if ( sg_tried && sg_triedFile == sg_brainFile3D )
        {
            return;
        }
        sg_tried = true;
        sg_triedFile = sg_brainFile3D;

        tString path;
        char const * name = sg_brainFile3D;
        if ( !name[0] )
        {
            path = "";
        }
        else if ( name[0] == '/' )
        {
            path = sg_brainFile3D;
        }
        else
        {
            path = tDirectories::Var().GetReadPath( name );
            if ( path.Len() <= 1 )
            {
                path = tDirectories::Data().GetReadPath( name );
            }
        }

        std::string error;
        if ( path.Len() <= 1 )
        {
            error = "not found in the var or data directories";
            sg_net = gBrainNet3D();
        }
        else if ( sg_net.Load( path, error ) && sg_net.Inputs() != gObserve::Size )
        {
            error = "it was trained for another observation size";
            sg_net = gBrainNet3D();
        }
        else if ( sg_net.Loaded() && sg_net.Actions() != gObserve::ActionCount )
        {
            error = "it was trained for another number of actions";
            sg_net = gBrainNet3D();
        }

        if ( sg_net.Loaded() )
        {
            con << "3D bots: driving the AI with the trained network " << path << " ("
                << sg_net.Parameters() << " numbers).\n";
        }
        else
        {
            con << "3D bots: could not use the trained network " << sg_brainFile3D << ": " << error.c_str()
                << ". The AI bots keep the classic AI.\n";
        }
    }
}

int & gBrain3D::Mode()
{
    return sg_brain3D;
}

bool gBrain3D::Drives()
{
    if ( !sg_brain3D )
    {
        return false;
    }
    sg_LoadIfNeeded();
    return sg_net.Loaded();
}

bool gBrain3D::Hybrid()
{
    return sg_brain3D == 2;
}

REAL gBrain3D::Step()
{
    return sg_brainStep3D > .01 ? sg_brainStep3D : .01;
}

REAL gBrain3D::Hold()
{
    return sg_brainHold3D > 0 ? sg_brainHold3D : 0;
}

bool gBrain3D::Danger( gCycle * cycle, gObserve::Result const & observed, REAL factor )
{
    if ( !cycle || sg_brainTrigger3D <= 0 )
    {
        return false;
    }
    REAL speed = cycle->Speed();
    REAL base = gCycleMovement::BaseSpeed3D();
    if ( speed < base )
    {
        speed = base;
    }
    if ( speed <= 0 )
    {
        speed = 1;
    }
    REAL range = sg_brainTrigger3D * factor * speed;

    // only the ray straight ahead: the cycles drive along the axes, so a wall beside the
    // cycle (one it follows) is parallel to its way and no danger
    return observed.rayDistance[0] < range || observed.enemyDistance < range;
}

int gBrain3D::Decide( gCycle * cycle, gObserve::Result const & observed, REAL random1, REAL random2, REAL random3 )
{
    bool allowed[ gObserve::ActionCount ];
    bool const * shield = nullptr;
    if ( sg_brainShield3D > 0 && cycle )
    {
        REAL speed = cycle->Speed();
        if ( speed < 1 )
        {
            speed = 1;
        }
        REAL range = sg_brainShield3D * speed;
        bool ahead = observed.rayDistance[0] >= range;
        bool left  = observed.rayDistance[ gObserve::Rays / 4 ] >= range;      // ray 4
        bool right = observed.rayDistance[ 3 * gObserve::Rays / 4 ] >= range;  // ray 12
        allowed[ gObserve::Straight ]   = ahead;
        allowed[ gObserve::Brake ]      = ahead;
        allowed[ gObserve::Left ]       = left;
        allowed[ gObserve::DriftLeft ]  = left;
        allowed[ gObserve::Right ]      = right;
        allowed[ gObserve::DriftRight ] = right;
        allowed[ gObserve::Jump ]       = true;  // it may be the way out

        // in a dead end the shield has nothing better to offer
        if ( ahead || left || right )
        {
            shield = allowed;
        }
    }

    return sg_net.Decide( observed.values, float( sg_brainTemperature3D ), float( sg_brainError3D ),
                          float( random1 ), float( random2 ), float( random3 ), shield );
}

#endif
