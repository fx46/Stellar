# Assembly yard and robot cargo programs — 2026-11-15

New sessions now begin at a small worksite: **one cargo robot**, two depots, five linked 6 m navigation spans with a branch socket, a service bench/canopy, and a marked shallow iron deposit. The large quarry and distant giant props are left out of this fresh opening. `-legacyquarry` retains the previous scene, and saves restore their own scene.

The source depot contains **160 Stone + 32 Iron Ore**. Pockets start with **100 Stone + 40 Iron Ingots** for construction. These are finite startup grants: view changes, Home, programming and loading do not replenish them. The robot initially waits for the player to enable its program.

![First shift, walking scale](starter_yard/walking.png)

## Program the robot

Press **R** while aiming at a robot, selecting one in planning, or walking within 12 m. Use **Up/Down** to choose a field, **Left/Right** to change it, **Enter** to apply, and **Esc/RMB** to cancel.

The saved instruction list chooses:

1. Source and item filter: one catalogue item or any accepted item.
2. Batch ceiling, 1–40 units, and whether to wait for that batch or depart with the available load.
3. Destination: deliver until empty, then return.
4. Repeat or perform one delivery and stop; run or pause.

The editor shows the committed robot's live task/cargo separately from its draft. Cancelling changes no program. Applying preserves boarded freight: the filter governs further collection, and the destination must accept existing cargo. Source/target changes use the established route planner; the robot does not teleport or remotely transfer stock. A pause finishes boarded delivery and returns to the source bay. A paused bot retains that bay, so other bots may queue for it. One-delivery mode also returns home and pauses.

**O** opens planning. **T/5** extends the navigation foundations; **T/6** assigns another cargo robot. The network already replans when links change. This program is a bounded cargo instruction list, not a general branching blueprint language.

![Seven-unit iron program draft](starter_yard/program_full.png)

![Compact program interface, 960×540](starter_yard/program_compact.png)

![Completed delivery, planning view](starter_yard/planning.png)

## Presentation and runtime work

The worksite uses the shared instanced industrial kit: a bench, battery-sized service cases, cable, console and small canopy. Broader blended grading softens the yard edge. The workshop props hide when their supporting foundation is dismantled and return when it is replaced; the check runs on structure-geometry revision changes, not terrain traces every frame. The bench is scene dressing, not a new assembly/crafting system.

The program component has no independent tick. It edits plain data consumed by the existing fixed-step hauler simulation. It does not add global per-frame destination searches. Existing stock/fleet refresh limits and card-layout caching remain in place.

Fresh-game authoring is separated from save restoration. Loading a missing scene creates its frame/presentation and applies saved terrain, structures, stock and robot programs directly. A restored quarry rig does not re-author demonstration cuts, roads or bins. Geology is installed after old terrain jobs settle and before new mesh jobs run. Scene presentation is retained for subsequent switches. First-time scene asset/frame creation can still block briefly; no clean load-time or GPU improvement is claimed here.

## Persistence and verification

Save header **4** adds the YARD scenario section; HAUL payload **2** records each robot's program. Real HAUL v1 payloads migrate to their original any-accepted-item, available-load, 40-unit, repeating/running behaviour. Headers 1–3 remain readable as legacy scenarios when YARD is absent. Older executables reject header 4. Program drafts are transient and cancel before save/load. Reach/progress validation for the quarry's saved cut plans is retained.

Editor and Game Win64 Development builds pass; this is not a cooked/package claim. **53/53 automated tests pass**, including item filtering, exact batch waiting, available-load departure, one-delivery return, pause with cargo, program persistence, malformed programs and a genuine v1 hauler-payload migration. [Live recorded checks](starter_yard/checks.md) cover both UI sizes, physical delivery, freight conservation, support changes and cross-scene saves, plus the existing quarry and industrial regression runs. All verification uses scratch saves under `Saved/StarterPrograms`.

Reproduce from the project directory:

```powershell
.\Scripts\verify.ps1 -Only build,tests,starter,frontier,gate -Compact
```

This builds both targets, runs all tests, captures 1600×900 and 960×540 yard views, then runs the legacy excavation/industrial gates. It checks failure and completion markers, not just process exit status. `-yard=<folder>` exercises the normal startup choice; it does not force the starter scenario.

## Next against the guide

The [workshop/network slice](WORKSHOP_NETWORK.md) now adds detailed robot sockets/materials, a service workshop, five starter panel spans, 6 m chain placement, the V-key route/held-zone overlay, and shared-junction recovery. The [100/500-unit CPU and compact-traffic follow-up](FLEET_SCALING.md) is implemented, including cached stationary poses and migration-safe queue tests. The [rendered A/B follow-up](FLEET_RENDERING.md) now confirms the parked frame-time gain; an eight-robot contested junction and the first six-component body reduction are implemented in the workshop follow-up. Raw-ground movement and route-edit spikes still need work. Filled foundation-cell areas, automatic long-span splitting, larger connected fleets and deeper programming remain open. Continue refining robot wear, sockets, workshop materials and terrain/LOD transitions against the moodboard. This slice establishes a playable small beginning; it does not establish finished photorealism or fleet-scale optimization.
