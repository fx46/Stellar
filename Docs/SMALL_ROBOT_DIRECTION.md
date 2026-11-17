# Small autonomous industry — 2026-11-15

The default opening is now the [assembly yard with saved cargo programs](STARTER_YARD.md). The focus remains the early game: small robots that the player programs, on a network built from modular industrial foundations. The large quarry remains a useful art/regression environment; it is not the intended final starting scale. The [development plan](DEVELOPMENT_PLAN.md) now puts an assembly-yard opening, readable robot programs and foundation-network development ahead of free giant-drill placement.

## First implemented art increment

- Cargo vehicles now read as **2.6 m × 1.5 m ground robots**, with a low battery cassette, cargo-module locks, a protective sensor bridge, four treaded wheels, small headlamps and a live task light. Cargo fill still reflects actual inventory.
- Navigation decks have a crosswise panel grid, structural edge strips, coupling plates and sparse registration tabs. Highway edge paint, dashed centre lines and broad junction stop bars are removed. T/5 places the foundation links; T/6 assigns a cargo bot's existing load/unload loop. Player-facing construction labels use the new vocabulary.
- Deck contact height remains +5 cm over the graded bed. Roads/HAUL save records, network connectivity, cargo, costs and routing/reservations retain their existing meanings. Existing saves receive the new presentation without data conversion.
- Four wheels mean eight animated tire/hub instances instead of twelve, a **33% reduction in wheel transform updates per eligible robot**. Wheel animation is limited to 90 m instead of 180 m. Unchanged cargo fill no longer resubmits heap transforms/visibility. Main-body transforms and status materials retain their existing change guards. Materials/meshes remain instanced; the deck art is bounded per segment.

![Robot at walking scale](small_robots/robot.png)

![Panelled navigation foundations](small_robots/foundations.png)

![The current site from planning height](small_robots/planning.png)

The robot inspection is staged stationary on an existing deck for visual review. Functional freight/density/conservation checks run separately on the ordinary site. The saved board PDF was inspected against its workshop, small-bot, floor-panel and logistics references. Its other artists' images are not republished here.

## What remains

The [starter-yard follow-up](STARTER_YARD.md) adds an editable, saved cargo program over **load source → travel → unload target → return**: item, batch/wait conditions, repeat and run/pause. General branching/control-flow graphs, batteries as resources, interchangeable gameplay modules and flying drones remain future work. Visible modules establish the design vocabulary.

The network already replans after link edits and reserves junctions. Internally it still uses the tested straight-segment/lane graph. The [compact traffic/scaling follow-up](FLEET_SCALING.md) now applies a padded 2.8 × 1.6 m profile, with queue migration, crossing and deadlock checks. Junction geometry remains conservative. The [workshop follow-up](WORKSHOP_NETWORK.md) now adds 6 m panel chains, a route/held-zone overlay and an eight-robot contested-junction test. Filled cell areas and larger connected-fleet stress remain open. Grounded wheeled bots are the first form; flying/legged variants can follow.

Graphics are still an evolving art kit. The workshop follow-up adds socket/latch detail and a mesh-UV surface palette; authored wear/detail normals need further work; terrain strata/LOD transitions remain visible. No claim of finished photorealism or being “super optimized” is made from this four-robot scene. Initial [100/500-unit CPU measurements](FLEET_SCALING.md) now identify idle pose savings and unresolved raw-ground/route-edit costs. The [idle-checked rendered follow-up](FLEET_RENDERING.md) now confirms the 500-robot parked frame-time gain and continuing CPU costs while moving. The workshop follow-up captures a CPU trace and compares the new six-component body against the old eleven-component hierarchy; whole-fleet batching and further art refinement remain open.

## Validation and reproduction

Editor and Game Win64 Development builds pass; 49/49 existing automated tests pass. A previously hidden unity-build test-helper name collision was fixed. The dedicated visual tour checks per-robot component and per-segment instance bounds, and captures three forced 1600×900 views. [Recorded live checks](small_robots/checks.md) also cover the ordinary excavation and industrial delivery runs.

Use the existing frontier runner with `-frontierview=bots` for the inspection tour, or `Scripts/verify.ps1 -Only tests,frontier,gate` for the established functional suite. Scratch output for this pass is `Saved/SmallBots`. Visual inspection timings taken while tests/builds run are not a clean performance benchmark.
