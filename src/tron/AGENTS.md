# src/tron/ Directory

## Summary
Game logic and main application layer implementing the Armagetron lightcycle game. Built as `libtron.a` and the main executables.

**Doxygen Group**: `@defgroup Game` - Game library. Concrete classes for cycles, walls, score keeping (defined in README.md)

## Details

This directory contains the high-level game logic that builds upon the engine layer. It implements the actual Tron/lightcycle gameplay, AI opponents, game modes, menus, and application flow. The library is built as `libtron.a` and includes the main entry points for both the client (`armagetronad_main`) and dedicated server (`armagetronad_main_master`).

Key components include: the main game class (`gGame`) managing game state, rounds, and settings; AI system (`gAIBase`, `gAICharacter`) for computer-controlled players; arena management (`gArena`); cycle physics and movement (`gCycle`, `gCycleMovement`); game entities like explosions (`gExplosion`), walls (`gWall`), win zones (`gWinZone`), sensors (`gSensor`), sparks (`gSparks`), particles (`gParticles`); spawn system (`gSpawn`); HUD and UI (`gHud`, `gLanguageMenu`, `gLogo`, `gMenus`); server browser (`gServerBrowser`); game parsing (`gParser`) for map/config files; team management (`gTeam`); camera control (`gCamera`); and friends/server favorites system.

The `gGame` class inherits from `nNetObject` for network synchronization. Game settings (`gGameSettings`) configure match parameters. The module coordinates between engine (physics), network (multiplayer), render (graphics), and UI (menus) layers.

## Directory Structure

```
.
├── README.md             # Doxygen @defgroup Game definition
├── gAIBase.cpp            # AI base class (3D fork: rivals chase (Chase3D), get nervous next to an enemy and see walls too late (Mood3D), and keep out of their own traps when alone (Roam3D); hands the cycle to the trained network, always or in tight spots, and back; bots dodge holes in the floor and use the power of their side)
├── gAIBase.h             # AI base class header
├── gAICharacter.cpp       # AI character implementation
├── gAICharacter.h        # AI character implementation header
├── gBrain3D.cpp           # 3D fork, phase 5: the PPO-trained network that drives the AI bots (AI_BRAIN_3D 1, 0 on Android, also in the game settings menu; or 2: hybrid with the classic AI, trigger AI_BRAIN_TRIGGER_3D/HOLD_3D), its shield (AI_BRAIN_SHIELD_3D), read from bots/bot3d.bin
├── gBrain3D.h            # 3D fork: gBrainNet3D (the network, no game ties) and the gBrain3D settings
├── gObserve.cpp           # 3D fork: what a bot sees (92 numbers, plus ray distances and the nearest enemy for the hybrid) and gObserve::Apply, the 7 actions, shared by training and the game
├── gObserve.h            # 3D fork: observation layout and actions
├── gTrain3D.cpp           # 3D fork: training mode of the dedicated server (Unix socket to Python, virtual clock)
├── gTrain3D.h            # 3D fork: training mode header
├── gArena.cpp             # Arena/level management (3D fork: procedural arenas, their seed, and a match counter that gives every match new music)
├── gArena.h              # Arena/level management header
├── gArmagetron.cpp        # Main game entry point
├── gCamera.cpp            # Game camera control
├── gCamera.h             # Game camera control header
├── gCycle.cpp             # Lightcycle game logic; 3D fork: CYCLE_BOOST (speed for nitro), Rescue3D (local players slip past a wall end)
├── gCycle.h              # Lightcycle game logic header
├── gCycleMovement.cpp     # Cycle movement physics
├── gCycleMovement.h      # Cycle movement physics header
├── gExplosion.cpp         # Explosion effects
├── gExplosion.h          # Explosion effects header
├── gFloor.cpp             # Floor rendering
├── gGame.cpp              # Main game loop and state
├── gGame.h               # Main game loop and state header
├── gHud.cpp               # Heads-up display
├── gHud.h                # Heads-up display header
├── gLanguageMenu.cpp      # Language selection menu
├── gLanguageMenu.h       # Language selection menu header
├── gLogo.cpp              # Logo display
├── gLogo.h               # Logo display header
├── gMenus.cpp             # Menu system
├── gMenus.h              # Menu system header
├── gParser.cpp            # Configuration/map parsing
├── gParser.h             # Configuration/map parsing header
├── gParticles.cpp         # Particle effects
├── gParticles.h          # Particle effects header
├── gSensor.cpp            # Sensor logic
├── gSensor.h             # Sensor logic header
├── gServerBrowser.cpp     # Server browser
├── gServerBrowser.h      # Server browser header
├── gCity3D.cpp            # 3D fork: war for the city: map screen, rules, duels for the nine zones; saved in CITY_3D. Points earn units (UNITS_3D, by eTeam::scoreHook3D) that hire riders for a zone. Keeps where cycles crashed (CITY_MARKS_3D) and the news of the war (CITY_NEWS_3D). CITY_TERRAIN_3D 0 to 4 builds one terrain for tests
├── gCity3D.h             # 3D fork: war for the city header
├── gCityGen.cpp           # 3D fork: generator for the terrain of a zone (alleys, levels, bridges, avenues, plaza): two plans per terrain (one for the plaza), drawn as text and mirrored by half a turn; the seed picks, turns and mirrors them and makes the towers. Low blocks are roofs to ride on (gWallRim::PassesOver3D), decks and ramps join three floors. MakePads puts the pads (turbo, jump, nitro, shield) where they lead somewhere. Checked by test/gCityGen_test.cpp
├── gCityGen.h            # 3D fork: zone generator header, depends on nothing of the game
├── gCityLook.cpp          # 3D fork: draws the city: facades and tops of the towers made in code, windows that go on and off (CITY_LIGHTS_3D), lines of light in the streets and on ramps, news screens, crash marks, pads and shields (se_cityZonesHook3D, after the roofs); called by se_cityHook3D. While it is shown, gWall does not draw the walls of the city; in the calm view (FOCUS_3D) grey, without screens, and trails light the ground
├── gCityLook.h           # 3D fork: city drawing header; Blocks() and MapColor() are for the maps of the cockpit
├── gFeel3D.cpp            # 3D fork: short notices with a color for each kind of news (drawn by cCockpit) and vibration (HAPTICS_3D; Android: a message to GameActivity)
├── gFeel3D.h             # 3D fork: notices and vibration header; use Notice() for news while riding, not sn_CenterMessage
├── gScreen3D.cpp          # 3D fork: base of full screen menus that are touched directly (faction screen, city map)
├── gScreen3D.h           # 3D fork: full screen menu header
├── gSeedRandom.h         # 3D fork: random numbers from a seed, the same on every machine
├── gSide3D.cpp            # 3D fork: sides by color (blue jumps, red throws a ball that breaks walls, green grows its walls, orange erases floor) and when bots use those powers (BotPower); screen with four panels before a local game, SIDES_3D 1 (Android)
├── gSide3D.h             # 3D fork: sides header; the jump key goes to UsePower
├── gSparks.cpp            # Spark effects
├── gSparks.h             # Spark effects header
├── gSpawn.cpp             # Player spawning system
├── gSpawn.h              # Player spawning system header
├── gStuff.cpp             # Miscellaneous game utilities
├── gStuff.h              # Miscellaneous game utilities header
├── gTeam.cpp              # Team management
├── gTeam.h               # Team management header
├── gWall.cpp              # Wall management
├── gWall.h               # Wall management header
├── gWinZone.cpp           # Win zone logic
├── gWinZone.h            # Win zone logic header
├── gFriends.cpp           # Friends list management
├── gFriends.h            # Friends list management header
├── gServerFavorites.cpp   # Server favorites
└── gServerFavorites.h    # Server favorites header
```

## Technologies

- **Language**: C++
- **Build System**: Autotools
- **Dependencies**: libengine.a, libui.a, libnetwork.a, librender.a, libtools.a, thirdparty/particles

## Coding Conventions

- **Class Prefix**: `g` for game logic classes (gGame, gCycle, gArena, etc.)
- **Naming**: `sg_` prefix for global game state variables/functions
- **Game Loop**: `GameLoop(bool input)` in `gGame` drives simulation and rendering
- **Network Objects**: `gGame`, `gCycle` inherit from `nNetObject` for sync
- **Settings**: `gGameSettings` struct for match configuration
- **Menus**: `gMenus` implements in-game menu system
- **AI**: State-based AI with difficulty levels
- **Game States**: Finite state machine for match progression

## Key Patterns

- Singleton pattern for game state management
- State pattern for game modes and AI
- Observer pattern for game events
- Factory pattern for game object creation
- Mediator pattern for game coordination
- Command pattern for player actions

## Build System

- Compiled as `libtron.a` static library
- Main executables: `armagetronad_main` (client), `armagetronad_main_master` (dedicated server)
- `armagetronad_main` sources: `tron/gFloor.cpp` (entry point)
- `armagetronad_main_master` sources: `network/master.cpp`
- LDADD: `libtron.a libenginecore.a libengine.a libnetwork.a libui.a librender.a libtools.a`
- Includes `-I${top_srcdir}/src/thirdparty/particles -I${top_srcdir}/src/tron`
