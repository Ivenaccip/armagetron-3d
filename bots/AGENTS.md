# bots/ Directory

## Summary

3D fork, phase 5: the neural network that drives the AI bots, trained with PPO.

## Details

`bot3d.bin` holds the weights of the policy network (92 observations -> 128 -> 128 -> 7 actions,
tanh) trained in `batch/fork3d/entrenamiento/` and exported with `exportar_cerebro.py`. The game
reads it in `src/tron/gBrain3D.cpp` when `AI_BRAIN_3D` is 1 (the default, except on Android; also in the game settings menu); the file format is
described in `src/tron/gBrain3D.h`. A file with the same name in the user's var directory
(`~/.armagetronad/var/bots/bot3d.bin`) takes precedence, and `AI_BRAIN_FILE_3D` can point
anywhere else.

The current file is the best model of the `combate3` training (the one that won the most
rounds against the classic AI in the evaluation).

## Directory Structure

```
.
└── bot3d.bin   # the trained network (little endian, "B3D1")
```
