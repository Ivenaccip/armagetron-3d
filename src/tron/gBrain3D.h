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

#ifndef ArmageTron_gBrain3D_H
#define ArmageTron_gBrain3D_H

// 3D fork, phase 5: the bots driven by the network trained with PPO.
//
// gBrainNet3D is the network itself, with no ties to the game: it reads the weights from a
// small file and turns the 92 numbers of gObserve::Observe() into one of the 7 actions.
// The file (bots/bot3d.bin, written by batch/fork3d/entrenamiento/exportar_cerebro.py) is
// little endian:
//
//   char[4] "B3D1"
//   int32   version (1), inputs (92), actions (7), activation (1 = tanh, 2 = relu), layers
//   per layer: int32 outputs, int32 inputs, outputs*inputs float32 weights (row by row),
//              outputs float32 biases
//
// The hidden layers use the activation; the last one gives one score (logit) per action, the
// same numbers PPO turns into probabilities. Choosing from them has the two difficulty knobs:
// the temperature (scores divided by it before the draw; 0 = always the best) and the error
// (probability of an action at random).
//
// The gBrain3D namespace ties it to the game: settings AI_BRAIN_3D and the others, finding
// and loading the file, and driving a cycle.

#include <string>
#include <vector>

class gBrainNet3D
{
public:
    //! reads the network from a file; on failure, error says why and the network stays empty
    bool Load( char const * path, std::string & error );

    bool Loaded() const { return !layers_.empty(); }
    int Inputs() const { return inputs_; }
    int Actions() const { return actions_; }
    int Parameters() const;

    //! the score of each action for one observation (Inputs() numbers)
    void Scores( float const * observation, std::vector< float > & scores ) const;

    //! the action for one observation. random1..3 are uniform numbers in [0, 1): the first
    //! decides on an error, the second picks the action of the error, the third draws from
    //! the probabilities. allowed (Actions() flags, or null for all) limits the choice to some
    //! actions, as if the others did not exist; with none allowed, all are.
    int Decide( float const * observation, float temperature, float error,
                float random1, float random2, float random3, bool const * allowed = nullptr ) const;

private:
    struct Layer
    {
        int outputs = 0, inputs = 0;
        std::vector< float > weights;  // outputs * inputs, row by row
        std::vector< float > biases;
    };

    std::vector< Layer > layers_;
    int inputs_ = 0, actions_ = 0, activation_ = 1;
    mutable std::vector< float > a_, b_;  // scratch for Scores()
};

#ifndef GBRAIN3D_STANDALONE

#include "defs.h"

class gCycle;

namespace gObserve
{
    struct Result;
}

namespace gBrain3D
{
    //! AI_BRAIN_3D, for the menu
    int & Mode();

    //! true when the AI bots should be driven by the trained network, always (AI_BRAIN_3D 1) or
    //! in tight spots (AI_BRAIN_3D 2), and the network is loaded; it loads on first use and
    //! again when AI_BRAIN_FILE_3D changes
    bool Drives();

    //! true for AI_BRAIN_3D 2: the classic AI drives and the network takes the cycle when the
    //! way ahead or an enemy gets close (see Danger)
    bool Hybrid();

    //! game seconds between two decisions (AI_BRAIN_STEP_3D, as TRAIN_STEP when training)
    REAL Step();

    //! game seconds the network keeps the cycle after the danger is over (AI_BRAIN_HOLD_3D)
    REAL Hold();

    //! the hybrid trigger: true when the wall or void straight ahead, or the nearest enemy on
    //! about the same deck, is less than factor * AI_BRAIN_TRIGGER_3D seconds away at the
    //! cycle's speed (never less than the base speed, so a braking cycle still sees it coming)
    bool Danger( gCycle * cycle, gObserve::Result const & observed, REAL factor );

    //! picks an action for what the cycle sees, with the difficulty knobs and the shield
    //! (AI_BRAIN_SHIELD_3D: no turning or going on into a wall closer than that many seconds);
    //! random1..3 as in gBrainNet3D::Decide
    int Decide( gCycle * cycle, gObserve::Result const & observed, REAL random1, REAL random2, REAL random3 );
}

#endif

#endif
