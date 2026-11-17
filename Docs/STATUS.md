# Current state

What exists on branch `milestone-0`, as of 2026-11-16. Each section links to the document with the
details and evidence. Open work is in [BACKLOG.md](BACKLOG.md); direction is in
[DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md).

Verification: `.\Scripts\verify.ps1` builds both targets, runs the 61 automation tests and the
automated game runs (see the [README](../README.md#verify)).

## Scenarios

- **Assembly yard** (default for a new game). One paused cargo robot, two depots (the source holds
  160 Stone and 32 Iron Ore), five 6 m navigation spans with a branch socket, a service bench and
  canopy, and a shallow iron deposit. Pockets start with 100 Stone and 40 Iron Ingots. Stock is
  finite. See [STARTER_YARD.md](STARTER_YARD.md).
- **Quarry** (`-legacyquarry`). An authored excavation site: an 8 m drill cutting real terrain, ore
  and spoil bins, four cargo robots, the refinery chain and a lit cavern service bay. **J** sets the
  drill's feed endpoint, **K** runs it. See [FRONTIER_SLICE.md](FRONTIER_SLICE.md),
  [QUARRY_ENVIRONMENT_PASS.md](QUARRY_ENVIRONMENT_PASS.md) and [PLAYER_CUT_PLANS.md](PLAYER_CUT_PLANS.md).
- **The planet.** A 1000 km planet you can walk, fly and dig anywhere on. The test site from
  milestone 0 is still built for the quarry and the automated runs. See [MILESTONE_0.md](MILESTONE_0.md).
- Saves (`Ctrl+S` / `Ctrl+L`) restore their own scenario. Save header 4; older saves load.

## Robots and programs

- One robot type: a 2.6 × 1.5 m wheeled cargo robot. Six components each (root, Nanite body of
  6,048 triangles, two wheel batches, cargo, status light). `-legacyrobotbody` restores the old
  eleven-component body for comparison. See [WORKSHOP_NETWORK.md](WORKSHOP_NETWORK.md) and
  [SMALL_ROBOT_DIRECTION.md](SMALL_ROBOT_DIRECTION.md).
- Built with **T**, **6** (11 Iron Ingot + 10 Stone): pick where it loads, then where it unloads.
- Cargo program (**R**): source and item filter, batch size 1–40, wait for a full batch or leave
  with what is there, destination, repeat or one delivery, run or pause. Saved with the robot. See
  [STARTER_YARD.md](STARTER_YARD.md).
- Not done: branching programs, batteries as a resource, interchangeable modules, flying or legged
  robots, robot assembly.

## Foundations and floors

- Navigation spans (**T**, **5**): 6 m panels on the site grid, or free spans of 4–64 m (**B**).
  Ramps up to 12%; end height adjusts in 0.25 m steps. Building from the middle of a clear span
  splits it into two at a socket. 1.5 Stone per metre. See [WORKSHOP_NETWORK.md](WORKSHOP_NETWORK.md)
  and [WORKSHOP_FINISH.md](WORKSHOP_FINISH.md).
- Floor areas (**T**, **7**): rectangles of 3–8 panels a side (18–48 m), 9 Stone per panel. Robots
  use four internal corridors and four edge ports; matching edges connect. The whole area is solid
  to walk on and build on. See [FLOOR_AREAS.md](FLOOR_AREAS.md).
- Other structures: foundation pads, depots, survey beacons, refineries. Dismantling refunds half.
- Not done: holes and per-cell removal, rotated floors, offset port junctions, merging split spans.

## Traffic

- Lanes, junctions and connectors are derived from straight links. Robots keep a gap, reserve
  junctions (and the room beyond them), queue at stops and report deadlocks. See
  [MILESTONE_2.md](MILESTONE_2.md).
- Traffic footprint 2.8 × 1.6 m (padded). Routes that an unrelated edit does not touch are kept;
  changed routes are replanned. See [FLEET_SCALING.md](FLEET_SCALING.md) and [FLOOR_AREAS.md](FLOOR_AREAS.md).
- Tested without rendering: eight robots on one contested junction (8,700 ticks) and twenty robots
  on a floor-area worksite with edits and a restore (16,204 ticks). Zero body overlaps, all freight
  accounted for.
- **V** in planning shows the selected robot's route (cyan) and held zones (amber).
- Not done: signals, lane classes, waiting bays, throughput at junctions under load (in progress).

## Factory

- Machines have local input and output buffers and ports; depots store items; the refinery smelts
  ore. No shared pool: everything moves by robot or by hand (**E** / **Shift+E**). See
  [MILESTONE_1.md](MILESTONE_1.md).
- Construction is paid from the pockets (Stone from digging, Iron Ingots from the refinery).
- The milestone 1 gate (`-gate`) mines iron, hauls it through the refinery to a far depot, removes
  and rebuilds a road, saves and loads mid-trip, and counts iron every frame.

## Terrain

- Octree LOD with Transvoxel meshing, 8 m leaf nodes (0.25 m cells), sparse copy-on-write edits,
  sections merged by sibling groups, static mesh draw path. See [README](../README.md#how-the-big-planet-works)
  and [VISUAL_PERFORMANCE_PASS.md](VISUAL_PERFORMANCE_PASS.md).
- Geology: regolith, banded sandstone, basalt, iron sheets, copper pockets, quartz; hardness changes
  digging speed. Landforms: ranges, valleys, mesas, spires, dunes, scree.
- Tools: sculpt (dig, fill), grading, the quarry drill. The astronaut collides with the density
  field, so new cuts are walkable at once.
- Open: blocky shadow edges on slopes 1–3 km away, whole-cut swap when streaming.

## Rendering and art

- Hardware ray-traced Lumen by default (`-noraytracing` falls back), virtual shadow maps, Nanite
  rocks and industrial kit, instanced structures, dust haze and volumetric fog near the start
  site, colour grade, machine plumes. See [VISUAL_PERFORMANCE_PASS.md](VISUAL_PERFORMANCE_PASS.md).
- Project-owned materials and meshes, generated by `Scripts/build_*.py`: weathered industrial
  material, 512 px detail and normal maps, dark rubber, rock and quarry materials. See
  [WORKSHOP_FINISH.md](WORKSHOP_FINISH.md).
- HUD: native canvas panels, paged readouts, collapsed help (**H**). See
  [HUD_READABILITY_PASS.md](HUD_READABILITY_PASS.md).
- In progress: robot art, quarry cut-face texture, starter-yard haze and the red ground smear.

## Audio

- Procedural loops made by `Scripts/build_audio.py`: wind (louder up high, muffled underground),
  machine drones, refinery hum, drill. `stellar.Volume` sets the level, `-nosound` turns it off.
- Not done: robot motors, footsteps, jetpack, occlusion.

## Performance

Measured on a Ryzen 7 9800X3D and RTX 5080, 1600 × 900, Development editor build in game mode.
These are fixtures, not a packaged build.

| Scene | Result | Source |
|---|---|---|
| Quarry site, frontier on | frame p50 3.85 ms, GPU 3.45 ms | [FRONTIER_SLICE.md](FRONTIER_SLICE.md) |
| Quarry environment, daylight | frame p50 / p95 4.34 / 5.04 ms | [QUARRY_ENVIRONMENT_PASS.md](QUARRY_ENVIRONMENT_PASS.md) |
| 500 robots parked (overhead) | frame p50 4.26 ms | [WORKSHOP_NETWORK.md](WORKSHOP_NETWORK.md) |
| 500 robots moving on foundations | frame p50 6.79 ms | [WORKSHOP_NETWORK.md](WORKSHOP_NETWORK.md) |
| 500 robots moving on raw ground | frame p50 17.43 ms | [WORKSHOP_NETWORK.md](WORKSHOP_NETWORK.md) |
| 50 robots near the camera | wheel CPU p50 0.07 ms | [WORKSHOP_FINISH.md](WORKSHOP_FINISH.md) |
| Network edit with 500 robots | about 6 ms in one tick | [FLEET_SCALING.md](FLEET_SCALING.md) |
| Terrain settling after a flight | about 2.7 s | [VISUAL_PERFORMANCE_PASS.md](VISUAL_PERFORMANCE_PASS.md) |

Compare builds with `Scripts/quick_ab.ps1` (alternating 45 s runs), on a quiet machine. Timings taken
while other Unreal instances or builds run are indicative only; `verify.ps1` lists such processes.

## Changelog

One line per increment. Details are in the linked documents and in git history.

- 2026-11-01 Port the 1000 km planet, astronaut and sculpt tool from Godot; milestone 0 terrain, test site, planning view and gate runs ([MILESTONE_0.md](MILESTONE_0.md)).
- 2026-11-02 Milestone 0 art pass and the moodboard machine compositions ([MOODBOARD.md](MOODBOARD.md)).
- 2026-11-09 Drop terrain fluids and terrain undo after the 0c spike ([FLUID_SPIKE.md](FLUID_SPIKE.md)).
- 2026-11-10 Review fixes (saves, uploads, collision, beacons) and the first visual/performance pass ([REVIEW_IMPROVEMENTS.md](REVIEW_IMPROVEMENTS.md), [VISUAL_PERFORMANCE_PASS.md](VISUAL_PERFORMANCE_PASS.md)).
- 2026-11-11 Factory nodes with local buffers; structure index; pawn split; instanced structures; haze and colour grade ([MILESTONE_1.md](MILESTONE_1.md)).
- 2026-11-12 Paid building, road and ramp kit, first hauler, milestone 1 gate; hardware ray-traced Lumen by default; weathered material; rougher terrain; static terrain draw path; quick A/B benchmark.
- 2026-11-13 Procedural audio; milestone 2 slice 1 (lanes, junctions, reservations, deadlock reports); fewer terrain sections ([MILESTONE_2.md](MILESTONE_2.md)).
- 2026-11-14 Excavation frontier and industrial art kit ([FRONTIER_SLICE.md](FRONTIER_SLICE.md)).
- 2026-11-14 HUD readability pass ([HUD_READABILITY_PASS.md](HUD_READABILITY_PASS.md)).
- 2026-11-14 Quarry benches, chipped faces, scree and spoil pile ([QUARRY_ENVIRONMENT_PASS.md](QUARRY_ENVIRONMENT_PASS.md)).
- 2026-11-15 Player cut plans for the quarry drill ([PLAYER_CUT_PLANS.md](PLAYER_CUT_PLANS.md)).
- 2026-11-15 Priority change to small robots on foundations; first small-robot art ([SMALL_ROBOT_DIRECTION.md](SMALL_ROBOT_DIRECTION.md)).
- 2026-11-15 Assembly-yard opening and saved cargo programs ([STARTER_YARD.md](STARTER_YARD.md)).
- 2026-11-15 Compact traffic profile, pose cache, 100/500-robot CPU profile ([FLEET_SCALING.md](FLEET_SCALING.md)).
- 2026-11-15 Rendered 100/500-robot benchmark on an idle GPU ([FLEET_RENDERING.md](FLEET_RENDERING.md)).
- 2026-11-16 Six-component robot body, 6 m panel chains, route overlay, eight-robot junction test ([WORKSHOP_NETWORK.md](WORKSHOP_NETWORK.md)).
- 2026-11-16 Floor areas and the twenty-robot worksite ([FLOOR_AREAS.md](FLOOR_AREAS.md)).
- 2026-11-16 Surface materials, nearby-fleet wheel batching, span splitting and ramp heights ([WORKSHOP_FINISH.md](WORKSHOP_FINISH.md)).
- 2026-11-16 Item validation against the item list; one verification runner (`Scripts/verify.ps1`); docs reorganised around this file.
