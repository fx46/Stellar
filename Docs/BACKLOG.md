# Backlog

The open work, checked against the code and docs on 2026-11-16. Grouped by theme, most important
theme first; within a theme, most important first. What already works is in [STATUS.md](STATUS.md).
Direction: small programmable robots on modular foundations first, giant machines later
([DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md)).

Markers: **in progress** (being worked on this round), **partly done** (what exists is stated),
open otherwise. Remove an item when it is done and add a line to the STATUS changelog.

## 1. Robot traffic on foundations

- **In progress: floor-area traffic throughput and junction conflicts.** Floor areas use four sparse
  corridors and a reserved centre crossing; junction geometry is conservative (radii 3.5–8 m). The
  20-robot worksite works but throughput under load has not been measured or improved
  ([FLOOR_AREAS.md](FLOOR_AREAS.md), [FLEET_SCALING.md](FLEET_SCALING.md)).
- **In progress: span-removal recovery check.** Removing a span under or near a queue: robots must
  stop, report no route and resume when the span is rebuilt. Disconnect/reconnect is tested on a
  cleared floor and an eight-robot junction; removal beneath a live queue is not.
- Shared-bay parking can block unfinished deliveries when paused robots hold source or target bays.
- Network edits cost about 6 ms in one tick with 500 robots (linear endpoint search, synchronous
  route rebuilds). Index endpoints and budget route invalidation.
- Connected-junction stress beyond eight robots, and 50-robot connected sites. The 500-robot CPU
  fixture uses independent corridors, not a shared network.
- Milestone 2 items not started: signals, lane classes, depot entrances, waiting bays, route
  validation before dispatch, congestion overlays ([MILESTONE_2.md](MILESTONE_2.md)).

## 2. Fleet performance

- **In progress: fleet-wide robot instancing and ground-pose caching.** Each robot still has six
  movable components (3,000 at 500 robots). Moving 500 robots costs 17.4 ms per frame on raw ground
  (density traces every frame) and 6.8 ms on foundations ([WORKSHOP_NETWORK.md](WORKSHOP_NETWORK.md)).
  Parked poses are already cached.
- Structure status lamps are one static-mesh component each; fold them into the instanced batches
  with per-instance emissive.
- Walking-distance and cavern GPU budgets at higher resolutions; only 1600 × 900 is measured.

## 3. Art against the moodboard

- **In progress: robot art** for the cargo robot (authored wear and detail are still missing).
- **In progress: quarry cut-face texture** for freshly cut rock faces.
- **In progress: starter-yard haze and the red ground smear** in the opening view.
- Blocky shadow edges on slopes 1–3 km away: the coarse octree mesh itself casts them. Needs denser
  geometry at that range or a softer sun penumbra. Shadow bias does not help.
- Haze only exists within about 6–20 km of the start site (height fog is planar in world Z). Needs a
  fog that follows the planet. No dust storms.
- Partly done: terrain close-up. Crags, strata terraces, dunes and scree exist; sand and industrial
  surfaces have 512 px detail normals. Broad geological colour transitions and material variety are
  still weak.
- Partly done: cavern lighting. The quarry cavern has a lit service bay; no emissive ore veins, cave
  fog or teal/lava palette elsewhere.
- Partly done: worn machines. A weathered material exists; no decals or wear authored per machine.
- Distant life: convoys, walkers and aircraft at scale. Robots, the drill and plumes move; the giant
  props are static.
- Section view for underground sites (asked for in [MOODBOARD.md](MOODBOARD.md)).

## 4. Gameplay systems

- Branching robot programs (beyond the bounded cargo instruction list), batteries as a resource,
  interchangeable modules, robot assembly, flying or legged robots.
- Floor areas: holes and per-cell removal, rotated floors, offset port junctions, merging split spans.
- Construction supply beyond the pockets (capacity 400): large floors need several smaller patches.
- Freely sited drill rigs: persist the rig pose, validate footing, swept footprint, loading access
  and cost ([PLAYER_CUT_PLANS.md](PLAYER_CUT_PLANS.md)). Deferred behind the small-robot loop.
- Schedule mobile factories and the wider robot module list in a milestone (the plan records them
  but places them nowhere).

## 5. Terrain and engine

- Whole-cut swap: a new cut appears only once every node is uploaded (0.2–5 s streaming). Swapping
  subtrees needs their borders stitched.
- Cached ray-tracing instances for terrain (about 0.4 ms of task-thread work per frame). Needs
  sections that never move once shown.
- VSM non-Nanite marking queue overflow at low sun. No visible cost measured; Nanite terrain or a
  far-field impostor would fix it.
- Enhanced Input: keys are polled through `PlayerKeys.h`; nothing is rebindable.
- HUD: native canvas. UMG, a retro-futurist style and planning port/link overlays are open
  ([HUD_READABILITY_PASS.md](HUD_READABILITY_PASS.md)).
- Data assets for structure types, sizes, ports and recipes (hard-coded enums and switches now).
- World subsystem instead of `AStellarWorld::Get`, which iterates actors.
- More Insights trace scopes (13 now).
- Audio: robot motors, footsteps, jetpack, occlusion behind terrain.

## 6. Testing and hygiene

- **In progress: a `.clang-format` and a reformat.** Indentation and brace style are mixed (for
  example `PlanetTerrainActor.cpp`, `StellarHUD.cpp`, `FloorTool.cpp`).
- **In progress: move evidence images and sample archives to Git LFS.** `Docs/` holds 69 PNGs,
  7 `.csv.gz` archives and the moodboard `.docx` (about 147 MB) in plain git; only `.uasset` and
  `.umap` use LFS.
- Never tested: a cooked or packaged build, lower-end hardware, scalability settings (the project
  targets "Maximum" only).
- Load time: about 3.1 s with input held (measured before asynchronous save/load; remeasure).
- Build-mode placement through real mouse input has no automated test; the gates call the tool
  methods directly.
- Manual click-through of the beacon rename dialog (never done, see
  [REVIEW_IMPROVEMENTS.md](REVIEW_IMPROVEMENTS.md)).
- Continuous integration for `Scripts/verify.ps1`.
- `milestone-0` is not merged into `main`.
- The historical sections of [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md) still describe Godot code.

## Done since the 2026-11-11 audit

Kept short; details are in STATUS and the linked documents.

- Vehicles touch the ground through the density field or a foundation's deck height (no Chaos terrain collision).
- Structures and factory nodes indexed by ID and a 16 m spatial hash.
- `AAstronautPawn` split into views, tools, saves and `PlayerKeys.h`.
- Structures drawn as instanced batches.
- Weathered industrial material, smoke plumes, dust haze, colour grade, day cycle, golden-hour lift.
- Red speckle near the refinery chain fixed (rock colour fades in with depth).
- Procedural audio.
- Terrain on the static mesh draw path; far nodes merged into shared sections; float vertex upload.
- Hardware ray-traced Lumen by default.
- Moving machines and robots; HUD readability pass.
- A script for build, tests and screenshots (`Scripts/verify.ps1`).
