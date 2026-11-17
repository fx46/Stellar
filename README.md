# Stellar (Unreal Engine 5.8)

Stellar is a game about a robotic industrial civilization on a huge planet you can dig anywhere.
You start in a small assembly yard with one cargo robot. You lay modular foundations, program
small robots to move freight between depots and machines, and grow the network into a working
factory. Later goals are giant machines, interplanetary logistics and a stellar engine around a
star or black hole.

This branch is an Unreal Engine 5.8 / C++ restart of the Godot 4.7 project (`fx46/StellarGodot`,
`NewGodotProject`, commit `a0d7cc1`). The Godot repository stays the reference for systems not
rebuilt yet. Direction: [Docs/DEVELOPMENT_PLAN.md](Docs/DEVELOPMENT_PLAN.md) and the moodboard
([Docs/MOODBOARD.md](Docs/MOODBOARD.md)).

## Current state

A new game opens in the assembly yard: one paused cargo robot, two depots, a short panelled
foundation network and finite stock. You can program the robot, build 6 m foundation spans, floor
areas, depots and refineries, and dig or fill terrain. The older quarry scenario (`-legacyquarry`)
has a working excavation drill and a four-robot delivery chain. There are 61 automation tests and
several automated game runs. See [Docs/STATUS.md](Docs/STATUS.md) for the full state and changelog,
and [Docs/BACKLOG.md](Docs/BACKLOG.md) for open work.

## Build and run

Requirements: Unreal Engine 5.8 (Epic launcher) and Visual Studio 2022 with the "Game development
with C++" workload. Git LFS is needed for `.uasset` and `.umap` files.

Build the editor target (or right-click `Stellar.uproject` and generate Visual Studio project files):

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" StellarEditor Win64 Development -Project="$PWD\Stellar.uproject" -WaitMutex -NoHotReloadFromIDE
```

Use target `Stellar` instead of `StellarEditor` for the standalone game. The first build in a fresh
checkout is a full build and takes a few minutes.

Open `Stellar.uproject` and press Play, or run the game directly:

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\Stellar.uproject" -game -windowed -ResX=1600 -ResY=900
```

The map (`/Game/Maps/Planet`) is empty on purpose: `AStellarWorld` builds the planet, sky, light
and the starting site at runtime.

Useful options:

| Option | Effect |
|---|---|
| `-legacyquarry` | Start in the quarry scenario instead of the assembly yard |
| `-starteryard` | Force the assembly yard |
| `-notestsite` | Bare planet, no site |
| `-nofrontier` | Quarry scenario without the excavation drill |
| `-noraytracing` | Software Lumen instead of hardware ray tracing |
| `-nosound` | No audio (`stellar.Volume` in the console sets the level) |

## Verify

`Scripts/verify.ps1` builds, runs the tests and the automated game runs, and prints a table with
each stage's result and duration. Every Unreal launch has a timeout and is killed if it hangs.
Output goes to `Saved/Verify/<timestamp>`, with a `summary.md`.

```powershell
.\Scripts\verify.ps1                                   # build, tests, gate, starter (4-5 minutes)
.\Scripts\verify.ps1 -Only gate                        # one game run, about 75 s
.\Scripts\verify.ps1 -Only tests,frontier,floors       # pick stages
.\Scripts\verify.ps1 -Only starter,floors,workshop -Compact   # also run UI stages at 960x540
```

| Stage | What it runs |
|---|---|
| `build` | `StellarEditor` and `Stellar`, Win64 Development |
| `assets` | The `build_*.py` asset generators (`-AssetScripts` picks which) |
| `tests` | All automation tests (`Automation RunTests Stellar`), headless |
| `gate` | Milestone 1 delivery gate (`-gate`); `report.md` must say ALL PASS |
| `starter` | Assembly yard and cargo-program editor (`-yard`) |
| `frontier` | Quarry excavation gate (`-frontier`) and nine views |
| `cutplans` | Drill cut-plan survey (`-frontier -frontierview=cutplan`) |
| `floors` | Floor areas and the twenty-robot worksite (`-floorarea`) |
| `workshop` | Workshop robots and the panel network (`-workshop`) |
| `network` | Span splitting and ramp editing (`-networkedit`) |
| `tour` | Screenshot tour from eye height to 30 km (`-shots`) |
| `quick` | 45 s frame-time benchmark (`-quickbench`) |
| `trial` | Planetary traversal trial (`-trial`) |

A game run passes when it exits cleanly within its timeout, logs `Automation finished`, has no
`TRIAL FAIL:` line or material compile failure, and wrote its report and screenshots. The script
also lists other Unreal, build (`dotnet`, `cl`, `link`) and `javaw` processes, because they make
timings unreliable.

Benchmarks (all use the same module, `Scripts/StellarRun.psm1`):

- `Scripts/quick_ab.ps1` compares two builds with alternating quick benchmarks; `quick_summary.py`
  summarises them. Use this, not separate sessions, to compare frame times.
- `Scripts/profile_fleet.ps1` runs the 100/500-robot CPU and presentation fixtures (`-Render` for GPU).
- `Scripts/profile_close_fleet.ps1` runs the 20/50-robot walking-distance fixture.
- `Scripts/compare_quarry.ps1` compares the quarry with and without its environment pass.
- `Scripts/summarize_workshop.py` summarises `profile_fleet.ps1` body comparisons.

The rendered timing scripts wait until the GPU is idle (three readings at or below 5%).

## Assets

The project's assets are generated from code with Unreal's Python commandlet. Rerun a script after
changing it, from the project directory:

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Stellar.uproject" -run=pythonscript -script="$PWD\Scripts\build_content.py" -unattended -nosplash -nullrhi
```

| Script | Writes |
|---|---|
| `build_content.py` | Base materials (terrain, solid, ghost, brush cursor) and the empty map |
| `build_audio.py` | Procedural sound loops in `/Game/Audio` (`STELLAR_AUDIO_ONLY=SW_Wind,...` limits it) |
| `build_visual_assets.py` | Textures, Nanite rocks and machinery materials in `/Game/Visual` |
| `build_frontier_assets.py` | Industrial kit meshes (`SM_Frontier_*`); needs `build_visual_assets.py` |
| `build_quarry_assets.py` | Quarry rock textures, materials and fragments |
| `build_robot_assets.py` | Cargo robot body and its materials (`Robot_*`) |
| `build_workshop_surfaces.py` | Workshop micro-surface maps; run after `build_robot_assets.py` |
| `convert_tables.py` | Regenerates `TransvoxelTables.*` from the Godot tables (not an asset) |

`.\Scripts\verify.ps1 -Only build,assets` runs the generators in that order.

## Controls

| Input | Action |
|---|---|
| WASD / Left Shift | Walk / sprint; while flying, view-relative flight / boost |
| Mouse | Look |
| Space | Jump; hold, or press again in the air, for the jetpack |
| Space / Left Ctrl or C while flying | Thrust up / down; release everything to brake and hover |
| RMB | Sculpt: remove a broad shallow layer under the contour |
| Ctrl+RMB (standing) | Grade a flat pad at the height where you started |
| LMB | Fill: build the ground up with the same brush (free); built ground is fill |
| Wheel / Shift+wheel | Brush pace (normal max 1 bite/s, god mode uncapped) / brush size |
| O | Planning view: WASD pan, Q/E or middle-drag turn, wheel zoom, cursor inspect, LMB select; O or Esc back |
| V (planning) | Toggle foundation links and the selected robot's route (cyan) and held zones (amber) |
| T | Build mode, walking or in planning. LMB place, RMB or X remove (refused while it holds items). Paid from the pockets (Stone from digging, Iron Ingots from the refinery); dismantling refunds half |
| 1 / 2 / 3 / 4 (build mode) | Foundation pad / depot / survey beacon / refinery. R or wheel rotates 15 degrees (Shift+R back; in planning, Shift+wheel) |
| 5 (build mode) | Navigation foundations: LMB start, then LMB to extend 6 m panels (1.5 Stone per metre). Aim at a socket in a clear span to branch from it (the span splits). R / Shift+R or wheel raises / lowers the end by 0.25 m. Endpoints match height automatically. Ramps up to 12%. RMB cancels |
| 6 (build mode) | Cargo robot (11 Iron Ingot + 10 Stone): LMB where it loads, then where it unloads. LMB an existing robot to give it a new loop (free, keeps its cargo). RMB or X on a robot dismantles it |
| 7 (build mode) | Floor area: LMB a corner, size an 18–48 m rectangle on the 6 m grid, LMB to build; 9 Stone per panel. Matching edge centres connect. RMB or X cancels a draft or dismantles an empty area |
| B (build mode) | Toggle snapping: 6 m panels or free spans (4–64 m); foundation pads on an 8 m grid, other structures 1 m |
| R (outside build mode) | Robot cargo program: aim at or select a robot, or stand within 12 m. Up/Down picks a field, Left/Right changes it, Enter applies, Esc or RMB cancels |
| E / Shift+E (at a depot or refinery) | Hand delivery: unload pockets into a depot or ore into a refinery / take a depot's stock or a refinery's output |
| N | Rename the selected or hovered survey beacon; Enter saves, Esc cancels |
| J (quarry) | Survey the drill: wheel sets the feed endpoint (up to 14 m), LMB commits, RMB / Esc / J cancels. The plan stays paused until K |
| K (quarry) | Run / pause the drill on its committed plan |
| L | Helmet lamp |
| G | God mode: infinite suit energy, uncapped pace, 120 m reach, free building |
| F | Development free camera; speed follows altitude, wheel boosts. F again drops you to the ground below |
| Home | Back to the start site |
| Ctrl+S / Ctrl+L | Save / load (`Saved/SaveGames/stellar_save.bin`, previous kept as `.bak`) |
| P | Performance overlay: frame percentiles, terrain nodes and triangles, memory |
| H | Toggle the full controls guide (the footer always shows the current context) |
| PgUp / PgDn | Page pocket and site-stock readouts |
| [ / ] (Shift: turn) | Lower / raise the sun; with Shift, move it around the horizon |
| Ctrl+1 / Ctrl+2 | Wireframe / freeze terrain LOD |
| Esc | Release the mouse (click to recapture) |

The bindings live in `Source/Stellar/Player/AstronautInput.cpp` (discrete keys), `BuildTool.cpp`
and `FloorTool.cpp` (build mode), `AstronautViews.cpp` and `AstronautPawn.cpp` (movement), and
`StellarHUD.cpp` (paging). All reads go through `PlayerKeys.h`.

## Automated runs

The game runs scripted scenes when given an output folder (absolute path). They write screenshots
and reports there, log `TRIAL PASS:` / `TRIAL FAIL:` lines, and quit. `verify.ps1` wraps them.

| Flag | Scene |
|---|---|
| `-gate=<dir>` | Milestone 1: mine, haul, smelt, remove and rebuild a road, save and load; `report.md` |
| `-yard=<dir>` | Assembly yard: walking, cargo program, planning, delivery and saves |
| `-frontier=<dir>` | Quarry: drilling, hauling, smelting, freight accounting, saves; `gate_report.md`. `-frontierview=` picks one view (`daylight`, `deck`, `cavern`, `planning`, `overview`, `landscape`, `compare`, `stockpile`, `contact`, `cutplan`, `bots`, `interface`, `layoutcheck`) |
| `-workshop=<dir>` | Four programmed robots on the workshop panel network |
| `-floorarea=<dir>` | Floor areas and twenty programmed robots |
| `-networkedit=<dir>` | Span branching, ramps and a delivery through the new junction |
| `-fleetbench=<dir>` | Robot presentation fixture (`-fleetcount=`, `-closefleet`, `-nofleetposecache`) |
| `-shots=<dir>` | Screenshot tour; `-only=views,machines,site` runs part of it |
| `-trial=<dir>` | Traversal trial across the planet: streaming, edit latency, memory, saves; `report.md` |
| `-quickbench=<dir>` | 45 s benchmark: site at rest, travel, far stop; `frames.csv`, `report.md` |

## Source layout

- `Source/Stellar/Terrain`: planet field and geology, octree, Transvoxel mesher, sparse edits, terrain sections, rock scatter.
- `Source/Stellar/Player`: astronaut pawn, motion, views, sculpt, build, floor, drill-survey and robot-program tools, saves.
- `Source/Stellar/Game`: world setup, scenarios, structures, factory, roads and lane graph, robots and their visuals, HUD, audio, automated runs.
- `Source/Stellar/Tests`: automation tests (`Stellar.*`).
- `Scripts`: verification, benchmarks and asset generators.
- `Docs`: plan, status, backlog and one document per increment, with evidence folders.

### How the big planet works

- **Coordinates.** Terrain and gameplay math run in the planet frame: doubles, metres, centre at
  the origin. `APlanetTerrainActor` sits at the planet's centre, rotated so the start site is at
  the top of the world with its ground at the world origin. Unreal's large world coordinates keep
  transforms in doubles and render camera-relative. Each node's mesh is node-local (floats,
  centimetres), its density evaluated with the node origin in doubles.
- **Streaming.** A thread-pool job selects the octree cut for the camera and meshes only nodes
  that are new, whose coarser neighbours changed or that an edit reached. Sections upload in
  batches while the old cut stays visible, then the whole cut swaps.
- **Edits.** `FTerrainEdits` stores density offsets in 16³ bricks only where someone has dug. The
  density anywhere is procedural plus trilinear offsets, so every LOD sees the same terrain. Edits
  are immutable snapshots computed off the game thread, one at a time.
- **Collision.** The astronaut moves against the density field itself: no collision meshes are
  cooked for terrain, nothing falls through terrain that is still streaming, and fresh cuts are
  walkable immediately. Robots use the same field, or a foundation's known deck height.
- **Sky.** A `SkyAtmosphere` concentric with the terrain gives aerial perspective over tens of
  kilometres; the warm directional light is the accretion disk's.

## Credits

Transvoxel algorithm and lookup tables © 2009 Eric Lengyel ([transvoxel.org](https://transvoxel.org/)),
used with attribution as permitted.
