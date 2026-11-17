# Excavation frontier — 2026-11-14

Implemented in the Unreal project at C:/Projects/Stellar. This is the first working industrial art slice from the moodboard alignment review: one supported excavation site, one large drill, a shared vehicle/structure vocabulary, and a complete physical delivery chain. It brings a narrow part of excavation and the representative art kit forward in the development plan.

## Play

New sessions open beside the quarry drill. **K** runs/pauses it; **O** switches to planning; the existing construction, assignment, delivery, save and load controls remain available. Home returns to the opening area. A completed 14 m cut reports completion rather than digging forever.

The drill creates an 8 m-diameter tunnel in real edited terrain. A narrow surveyed iron seam sits inside the surrounding rock, so cuts create both ore and spoil. Geology hardness changes the cutting interval. Ore and spoil enter separate nearby bins through loading chutes, then separate haulers carry them along the graded route. The old refinery chain makes ingots and moves them onward. There are four authored haulers across the site.

The drill reserves space for a complete cut before submitting a worker transaction. Full output storage stops new cuts; clearing/hauling freight resumes them. No material is credited until the terrain transaction commits. Fractional mining credit, buffered freight, completed distance and run/pause state save together in an optional FRNT section. Old saves load without creating a new factory; their terrain and existing layout remain authoritative. A replacement depot at a missing physical chute can reconnect; its hauler assignment can then be updated normally.

## Visual changes

- Rebuilt the crawler around exposed frames, radiator skids, tanks, hydraulic cylinders, pipework, service decks and a telescoping cutter feed. The head uses an authored helical mesh and rotates while the machine works.
- Six reusable Nanite assets: structural I-section, open grating, tyre, spoked hub, tread link and cutter. The deterministic Unreal asset-bake script is included; these are project-owned geometry, not copied reference artwork.
- Ordinary-sized stairs, doors and 1.1 m rails anchor scale. The service gallery and machine access steps have collision; save/teleport footing traces include their decks.
- The quarry, framed starter tunnel, loading interfaces, road and refinery form one site. The cavern has a cooler lit service manifold and utility frame. Its skid is scenery, not a new simulated reactor or recipe.
- Haulers have real wheel/hub shapes, wheel rotation, framed cargo beds, rock-shaped loads and smaller status lamps. Depots/refinery expose more structure instead of presenting one solid box.
- Reduced the global dust wash, distinguished an open cut from a roofed cave for ambient lighting, and set readable front daylight as the opening light. The parked walking-factory scale prop was moved into the distance. Megastructure window groups now contain ordinary-sized subdivisions.
- Drill sound and plumes follow work state. The volume setting applies to the new sound source.

![The working drill from walking height](frontier/01_daylight.png)

![The access gallery beside the machine](frontier/03_service_deck.png)

![One physical site in the planning view](frontier/04_planning.png)

![The cut and its machine from the rim](frontier/06_valley.png)

[Cavern service bay](frontier/05_cavern.png) · [Hauler close-up](frontier/07_hauler.png)

The [HUD readability follow-up](HUD_READABILITY_PASS.md) gives walking and planning instruments separate panels, paged item readouts, bounded fleet presentation and cached layout/readout work. It includes normal-HUD captures at three viewport sizes.

The [quarry environment follow-up](QUARRY_ENVIRONMENT_PASS.md) adds real cut benches, chipped faces, edited-ground-aware scree, gravel shoulders, dedicated rock detail and inventory-driven spoil presentation. Its validation extends the live gate to 25 checks.

## Optimization and resource limits

The verified scene uses **34 instanced mesh batches** for the detailed frontier, within its 60-batch gate. Its four haulers use **44 components: 11 each**, compared with 18 each in the prior visual builder (39% fewer). Those counts are structural improvements, not an FPS claim.

- Publish each kit's instances once per mesh/material batch, rather than issuing an update for every registered part.
- Reuse the six baked industrial meshes; their assets total 556,255 bytes on disk (about 543 KiB).
- Cull small details and grating at distance; omit their ray-tracing/shadow contribution. Preserve large structural shadows.
- Update visible wheel rotation only within 180 m. Update the cutter presentation at 30 Hz within 1.2 km; leave stationary transforms unchanged. Simulation continues separately at a bounded fixed step.
- Bound local shadowless work lights and disable them away from the viewer. Cache the edited-overhead sky probe at 4 Hz.
- Keep cutting/meshing on the existing worker paths and retain terrain residency, copy-on-write edits and asynchronous save/load architecture.

A clean repeat ran three alternating frontier-off/frontier-on pairs with the GPU at **0% utilization before every launch**, using the same executable, traversal path and forced 1600×900 resolution. On the RTX 5080 / Ryzen 7 9800X3D, the added frontier increased median site frame time from **3.755 to 3.846 ms (+0.091 ms)** and median GPU time from **3.308 to 3.448 ms (+0.140 ms)**. Travel frame time increased by 0.048 ms and the distant stop by 0.007 ms. Values are medians of three runs’ per-phase medians; [the full clean comparison](frontier/quiet_performance.md) includes p95s and run stability. This measures the cost of the added scene, not a before/after FPS gain from optimizations alone. The repeat also captured [seven working-site views and their frame times](frontier/quiet_views.md) and passed [all 14 live checks](frontier/quiet_gate_report.md).

Earlier [frontier-off](frontier/profile_off.md), [frontier-on](frontier/profile_on.md) and [seven-view](frontier/frame_report.md) timings were collected with external GPU contention (99% utilization even with Unreal closed). They are retained as historical evidence and superseded by the clean repeat for performance assessment.

Early previews were automatically reduced to 888×500 by the display limit. Verification now forces 1600×900 with -ForceRes; screenshot dimensions were checked. Those early timing samples are not mixed with the final evidence.

## Validation

- Unreal Editor and standalone Game Development targets build successfully. This is not a packaged/cooked-build claim.
- **44 of 44 automation tests pass.** New coverage checks fractional excavation conservation, output backpressure, malformed saves, industrial asset scale/Nanite settings and crossing occupancy after load/replanning. Existing world tests additionally check service-deck footing, paid spawn refunds and occupied-road removal.
- **14 of 14 live frontier checks pass:** actual terrain change, both hauling routes, real smelting, component budgets and exact save restoration. All **436 of 436 raw material units** were accounted for through the processing chain. [Full frontier gate](frontier/gate_report.md).
- The existing industrial gate passes, including safe disconnection/reconnection, restored running factories/haulers and zero iron drift over 1,685 tracked frames. [Full industrial gate](frontier/industrial_gate.md).
- Seven fixed rendered views were captured and inspected: ordinary daylight, active golden hour, service deck, planning, cavern, quarry rim and hauler. The live gate uses scratch saves under Saved/FrontierPass; it does not overwrite the player's save.
- The new PowerShell verification script parses successfully. No new lower-end GPU, cooked-build or long-distance residency claim is made by this slice.

## Safety and compatibility

Occupied loading bays refuse a new hauler and retain the construction materials. Occupied roads refuse dismantling and issue no refund. A hauler loaded or replanned inside a crossing claims its physical node before other traffic can enter. The industrial regression gate now deliberately clears the road before removing it.

## Reproduce

From the project directory:

~~~powershell
.\Scripts\verify.ps1 -Only build,tests,frontier,gate,quick
# To regenerate the project-owned industrial assets too:
.\Scripts\verify.ps1 -Only build,assets,tests,frontier,gate,quick -AssetScripts build_frontier_assets.py,build_quarry_assets.py
~~~

This builds, runs the complete test suite, captures the frontier, runs the original industrial gate and records the quick benchmark. Add the `trial` stage for the planetary traversal trial. Output goes to a timestamped `Saved/Verify` directory. (The original 2026-11-14 runs used `verify_frontier.ps1`, since replaced by `verify.ps1`.)

The scene can also be checked directly with UnrealEditor.exe Stellar.uproject -game -windowed -ForceRes -ResX=1600 -ResY=900 -frontier=<output-folder>. -frontierview=daylight, deck, cavern, planning, overview or landscape takes one comparison only. -nofrontier keeps the historical surface scenario available for comparison.

## Remaining scope

The installed rig now accepts [player-authored feed endpoints](PLAYER_CUT_PLANS.md), while its position, axis and bore remain authored. This is an initial industrial art kit. It does not add arbitrary rig placement, general socket-built robots, deep programmable dispatch, a mobile factory, a finished underground city or space logistics. The parked giant factory is still a scale prop. The scene establishes a shared place to iterate those systems and their visual language; passing tests does not declare the entire moodboard achieved.
