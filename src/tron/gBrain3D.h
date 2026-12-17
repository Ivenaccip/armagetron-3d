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
    //! the probabilities.
    int Decide( float const * observation, float temperature, float error,
                float random1, float random2, float random3 ) const;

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

namespace gBrain3D
{
    //! true when the AI bots should be driven by the trained network (AI_BRAIN_3D on and the
    //! network loaded; it loads on first use and again when AI_BRAIN_FILE_3D changes)
    bool Drives();

    //! game seconds between two decisions (AI_BRAIN_STEP_3D, as TRAIN_STEP when training)
    REAL Step();

    //! looks at the cycle and picks an action with the difficulty knobs; random1..3 as in
    //! gBrainNet3D::Decide
    int Decide( gCycle * cycle, REAL time, REAL random1, REAL random2, REAL random3 );
}

#endif

#endif
