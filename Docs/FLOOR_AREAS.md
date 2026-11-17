# Foundation floor areas — 2026-11-16

Follow-up: [surface materials, nearby fleet performance and span editing](WORKSHOP_FINISH.md) now adds the walking-view material pass, measured wheel batching, branch splitting and height-adjustable ramps. The evidence below records the initial floor-area increment.

The construction kit now includes filled industrial floor rectangles, with automatic navigation through four edge ports. Walking-scale details add panel fasteners, inset service covers, a workshop tool rail, removable sensor head and cable reel. The selected robot's planning overlay labels its current instruction, batch/cargo, loading bay and destination, and draws only the remaining route.

![Compact robots on a service floor](floor_areas/scale.png)

## Build an area

Press **T**, then **7**. Click a corner, move to size the rectangle, then click to commit. Corners snap at 3 m intervals so odd-width floor ports can align with existing 6 m spans; size changes stay in 6 m panels. **RMB / X** cancels an active draft; without a draft it dismantles the area under the cursor. **O** makes large placement easier. **T / 5** remains the smaller navigation-span/ramp tool.

Each side is **3–8 panels**, at **6 m per panel**: rectangles from **18 to 48 m**. Each panel costs **9 Stone**; the smallest area costs 81. Dimensions, cut/fill and cost appear in the footer. A bounded projected grid stays visible through terrain that will be excavated, so a buried ghost cannot hide the proposed footprint. The standard pocket capacity is 400, so areas costing more than that need smaller adjoining patches in normal play (god mode can place the full 8 by 8 stress floor). Construction supply beyond pockets is future work. The preview turns red for missing materials, overlap, excessive grading or walking reach. Fresh geometry and cost validation run again at commit; failed placement does not charge or leave partial patches. Empty dismantling refunds half, and refuses robots, supported structures, the astronaut or pockets that cannot receive the refund. Graded ground remains after dismantling, as it does for spans.

![Paid area preview](floor_areas/preview.png)

Rectangles store their own bounds and stable identity. Matching edge centres at the same height/alignment connect automatically; extending a patch with the same width is the simplest way to align them. Offset adjoining patches are refused with an explanation. Leave space for a navigation span/ramp to connect other layouts or levels. Ordinary span/ramp validation includes the full width against floors, preventing overlapping slabs even when their centrelines miss. Ramps retain the 12% limit.

The whole rectangle is solid for walking, cursor picking and structure support, including corners away from the internal navigation cross. Workshop dressing follows either its original pad or a replacement floor's actual height. The normal opening still has one paused cargo robot and finite materials; the twenty-robot scene below is a scratch verification fixture.

This first area increment uses four sparse internal navigation corridors per rectangle, with a reserved centre crossing and four edge ports. Robots use those corridors; they do not freely pathfind across every tile. Grid holes, per-cell removal, arbitrary orientations, offset port junctions and automatic splitting of older spans remain open. Two-way traffic and depot access retain the existing lane/reservation model.

![Twenty programmed robots with a selected route](floor_areas/worksite.png)

## Presentation and construction cost

All floor slabs, fasteners, covers and edge tabs share the existing regional material instance batches. There are no actors, components or ticks per floor cell. Even an 8 by 8 floor derives only four navigation records. The visible panel grid is independent of navigation density. Preview terrain probes are cached at 5 Hz unless grid position or terrain/structure/road revisions change; payment and reach remain current.

Unrelated construction now retains geometrically unchanged in-flight routes and remaps their transient graph indices and held zones. It preserves the robot's position, heading, progress and depot approach. Changed/deleted route geometry still replans; new shortcuts can be chosen on the next journey. A replan starting partway down a lane also retains the rear half of the body's lane occupancy. Depot goal selection accounts for the diagonal reach of a bay, allowing the outer bays in the twenty-robot worksite to connect correctly.

These changes address repeated invalidation and representation costs. This slice does **not** establish a new frame-time or GPU gain. The earlier [matched body measurements](WORKSHOP_NETWORK.md) remain the performance evidence. Large graph rebuild budgets, raw-ground grounding, wheel submission, walking-distance animation cost and 50-robot connected sites still need measured follow-ups.

![Workshop on the new floor](floor_areas/workshop.png)

The floor and workshop details follow the board's inhabitable industrial surfaces, assembly hardware and restrained warm metal/teal light. Authored material normals/wear, richer terrain contact and LOD/shadow transitions remain substantial visual work; this is an incremental kit improvement, not a claim that the moodboard is complete.

## Verification and persistence

Both **Win64 Development** targets build. **59 automated tests pass**. The floor test covers filled corner footing, edge connections, overlap and full-width span intersections, stable identity, generated-link reconstruction and genuine version-one road payload migration.

The engine-free twenty-robot test starts with 20 independent depot programs and exactly **1,600 Iron Ore**. It disconnects a cleared floor before dispatch, verifies all 20 report no route, rebuilds it, then runs **20 simulated minutes** with repeated unrelated floor additions/removals. Every robot completes at least three deliveries. It then restores the busy fleet from its serialized snapshot and runs another **6 minutes 40 seconds**, with every restored robot completing deliveries. All **16,204 fixed ticks** check physical body overlap and freight conservation; construction ticks also check continuous movement. The run has zero contacts and zero freight drift. Permanently parking robots in shared source/target bays can block unfinished deliveries; this fixture clears the floor before disconnection rather than forcing removal beneath a live queue. General deadlock-free shared-bay parking remains future work.

The rendered gates at **1600 × 900** and **960 × 540** exercise the real preview/commit tool, paid placement/refusal/refund, full-floor walking, occupied removal guards, adjoining area topology, an ordinary access ramp, player save/reload and twenty programs applied through the real editor. Each live robot delivers freight, traffic waits occur, and sampled frames retain all 1,600 units without body overlaps. Every robot's position/cargo is checked after reload. [Recorded checks](floor_areas/checks.md) also retain the earlier workshop, starter, frontier and industrial regression results. Screenshots are outside any performance measurement.

The outer save header stays at **4**; the road payload becomes **2**, adding saved rectangles and regenerating their navigation links on load. Version-one road payloads still load without inventing floors or changing saved robot positions/cargo. Older executables do not understand version-two road payloads. The standard asynchronous player save waits for queued grading before snapshotting. Gates use dedicated scratch files under `Saved/FloorAreas`; no player save is changed.

```powershell
.\Scripts\verify.ps1 -Only build,tests,floors,workshop,starter,frontier,gate -Compact
```

Next: improve material/terrain fidelity against the same walking views, measure a nearby moving fleet, then extend the construction kit with clearer branch/split editing. Keep the small programmable robot loop and actual physical stock as the guide.
