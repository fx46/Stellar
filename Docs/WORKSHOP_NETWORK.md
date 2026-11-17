# Workshop robots and modular foundations — 2026-11-16

Follow-up: [floor areas and the twenty-robot worksite](FLOOR_AREAS.md) add paid rectangular decks, full-area footing, more assembly/service detail and selected-program map labels. The measurements below describe this earlier body comparison.

The small workshop now has a detailed reusable cargo-robot body, service sockets/cases, a supported assembly cradle and wheel, canopy bracing/cabling, and grounded depot skirts/awning feet. The new opening uses **five 6 m foundation spans**, including a branch socket. Players can extend panels on a shared grid and inspect a selected robot's route and held zones in planning.

The moving-fleet follow-up also improves the measured overhead frame: at 500 robots on foundations, **20.09 → 6.79 ms** in the repeated same-binary body comparison. These are native 1600 × 900 presentation stress results, with simulation paused; the smaller live/engine-free junction checks separately exercise real delivery and traffic.

![Compact cargo robot and module sockets](workshop_network/robot.png)

## Walking-scale art and runtime representation

The 2.6 × 1.5 m cargo robot retains its wheels, battery, open cargo module and task light. Its fixed body is now one authored Nanite mesh: **6,048 triangles, four material slots**, rounded panel edges, square receivers, captive latch tabs and a three-aperture sensor face. A mesh-UV paint/steel/dark/lamp palette adds roughness grain, light surface variation and a low dust tint without the old cube-relative material mapping. Wheels, cargo fill and task status remain live.

Each robot uses **six components rather than eleven**: root, fixed body, two wheel batches, cargo and status light. At 500 that is **3,000 rather than 5,500** components. The body is shared as an asset; robots still have separate movable components. This is the first representation reduction, not a whole-fleet instancing/Mass conversion. `-legacyrobotbody` retains the old body hierarchy for matched measurement and missing-asset fallback. The verifier requires the detailed body to load.

The workshop now shows socket plates, tethered service leads, module locks, a replaceable wheel and an assembly cradle, roof seams/gutters, gussets and column shoes. Depot skirts extend below graded ground and awning posts reach their footings. This remains a developing art kit: authored wear/detail normals, terrain/LOD transitions and more ambitious lighting/composition still need work. Socket geometry is presentation; interchangeable gameplay modules and crafting are future features.

![Assembly and service workshop](workshop_network/workshop.png)

## Build and inspect the network

| Action | Control |
|---|---|
| Choose navigation foundations | **T**, then **5** |
| Start / extend a panel chain | **LMB** start, then aim and click to extend a 6 m span |
| Toggle panel grid / free spans | **B**; free spans retain the 4–64 m kit |
| Cancel a chain | **RMB** |
| Inspect routes and reservations | **O** planning, **V** overlay, click a robot |
| Edit a robot's real cargo program | **R** |

Snapped spans use cardinal directions in the site's frame, join nearby endpoints exactly, trace the ground at the new end and keep the existing material costs, grading/relief limits and **12% ramp limit**. Duplicate spans are refused before payment. The new yard starts with four spans across its original route and one south-facing branch. Starter freight/pockets and the single paused robot are unchanged. Old saves retain their actual layout, positions, cargo and programs; no save version changes.

Shared endpoints derive junctions automatically. Equal-width, aligned panel-size links (up to 6.2 m including slope/tolerance) keep their lane length through a seam. Their connector does not make an artificial loop when both endpoints coincide. Conservative node/access reservations remain. Straight seams do not accept off-network shortcuts: depots access proper ends/bends, and branches form junctions. This fixes the short-link reservation chain that prevented robots leaving occupied source/destination bays, and unsafe merging through different nearby seams. Longer legacy joints retain their established behavior.

Connectivity still follows the lane graph's endpoint rules. The new panel mode refuses unsupported mid-span attachment to an old long link; it does not split old links automatically. Free-form intersections do not create a junction unless endpoints meet. Building broad filled cell areas, arbitrary grid orientations and automatic splitting remain open.

The **V overlay is optional and planning-only**: muted link centrelines, cyan selected route, amber held zones. It reads existing route/reservation state and has bounded drawing work (768 segments); it does not run another path search. It is transient and does not change saves or traffic priority. Select a robot to inspect its live program/task alongside it.

![Four programmed robots sharing a junction](workshop_network/network.png)

## Working traffic and stock

The normal opening remains one robot with finite stock; the four-robot demonstration is a scratch-only verification fixture. It uses the real cargo-program editor, four depots, eight panel links and exactly **512 iron ore**. Every robot completes three deliveries, waits for reservations, parks before a panel is dismantled, reports a missing route on disconnection, and resumes automatically after rebuilding. Both UI sizes verify this flow, save/reload connections and paid placement.

The new engine-free contested-junction test goes further: **eight robots**, independent bays, straight and turning routes on panel corridors, ten minutes of initial work plus pause/disconnect/reconnect. Every robot completes deliveries and recovers; body overlap, shared junction occupancy and freight drift are checked on every one of **8,700 fixed ticks**. All **3,200 iron ore** remain accounted for.

The live check also uncovered a stock-readout lifetime bug. `SiteStock` iterated `Contents()` on a temporary hauler aggregate. Keeping that aggregate alive now makes distributed stock include boarded cargo reliably; transport itself is unchanged. The 512-unit live check covers the readout while cargo moves, as well as final physical totals.

## Measured body comparison

A baseline CPU trace showed substantial instanced-mesh render-data rebuilding, material enumeration, proxy/bounds and scene-update work. [Selected exported scopes](workshop_network/baseline_trace_scopes.csv) are diagnostic totals over a broad trace interval that also includes setup/verification; they are not per-frame phase timings. Original `.utrace` and exports remain under `Saved/WorkshopSlice/baseline-trace`.

The timed comparison uses the **same binary**, cache enabled, **old → new → new → old**, with 100 then 500 units each time. All eight launches passed three consecutive ≤5% prelaunch GPU readings. UE 5.8 Development Editor in game mode, D3D12/SM6, Ryzen 7 9800X3D, RTX 5080/621.14. Output **1600 × 900**, `r.ScreenPercentage=100` confirmed in every log, existing Lumen/hardware ray tracing/VSM settings, no builds or trace capture during timing. Eight seconds per phase after warmup/terrain settling. Screenshots and memory snapshots sit outside the timed phase.

This compares the **baked body plus its material/art refresh** against the previous hierarchy, not an isolated component-count change. These numbers also should not be directly compared with the [earlier rendering report](FLEET_RENDERING.md), whose internal rendering resolution was unrecorded. Moving phases update every root every frame, beyond normal 10 Hz simulation cadence.

Wheel rotation retains its existing 90 m distance limit. This overhead composition does not represent the animation cost of a crowd viewed at walking distance; that needs a separate view/budget.

The final old-body leg was initially launched with the new body. Component-count validation rejected that mislabelled run, and it was rerun with the correct flag. The rejected run is excluded from the table/samples; it is an intervening extra run before the last retained old-body measurement, so the session was not an uninterrupted four-run sequence.

Milliseconds, old → new; medians of the two per-run percentiles. `moving` is raw ground; `network_moving` is foundations. Two repeats are a practical comparison, not a confidence interval.

| Robots | Phase | Frame p50 / p95 | GPU p50 | Pose CPU p50 | RHI draws p50 |
|---|---|---:|---:|---:|---:|
| 100 | idle | 4.13 / 4.87 → 4.07 / 4.74 | 3.21 → 3.21 | 0.05 → 0.05 | 379 → 379 |
| 100 | moving | 6.39 / 7.62 → 4.76 / 6.24 | 3.27 → 3.28 | 3.34 → 3.30 | 379 → 379 |
| 100 | network_moving | 5.12 / 5.93 → 4.23 / 4.99 | 3.30 → 3.32 | 0.71 → 0.35 | 379 → 379 |
| 500 | idle | 4.55 / 5.56 → 4.26 / 5.10 | 3.33 → 3.29 | 0.26 → 0.22 | 379 → 379 |
| 500 | moving | 34.14 / 37.65 → 17.43 / 19.74 | 3.85 → 3.55 | 19.45 → 14.02 | 379 → 379 |
| 500 | network_moving | 20.09 / 23.31 → 6.79 / 7.98 | 3.92 → 3.48 | 4.97 → 2.06 | 375 → 375 |

The old hierarchy showed noticeable run-to-run variation; both new-body runs were much closer. The 500-unit foundation phase is shown separately so the aggregate does not hide that spread:

| Run | Frame p50 ms | Frame p95 ms |
|---|---:|---:|
| body-old-1 | 18.39 | 20.43 |
| body-new-1 | 6.96 | 8.22 |
| body-new-2 | 6.63 | 7.74 |
| body-old-2 | 21.79 | 26.19 |

Whole-scene RHI draw counts remain almost unchanged (roughly 375–379). The gain is consistent with less CPU component/proxy update work and the body/material refresh; these data do not establish fewer frame-wide RHI draw calls.

Raw-ground movement remains **34.14 → 17.43 ms** at 500 in this fixture; density traces and further component/wheel work remain optimization targets. Scope/thread times overlap and must not be added together. RHI draw counts cover the whole scene, are frame-lagged, and do not equate to robots or material sections under Nanite.

[Per-run timings, draws, process memory and component counts](workshop_network/summary.csv), [all frame/scope samples](workshop_network/samples.csv.gz), [source hashes](workshop_network/source_hashes.txt), and [benchmark checks](workshop_network/benchmark_checks.md) retain outliers. Process physical/virtual memory is sampled once at each phase end and includes the entire engine/world; it does not isolate robot allocation or measure GPU VRAM. The real simulation benchmark remains independent corridors, not a 500-robot shared junction. Packaged builds, higher resolutions, walking/cavern GPU budgets and large connected networks still need their own measurements.

## Verify and reproduce

Both Win64 Development targets build. **57 automated tests pass**. [Recorded live checks](workshop_network/checks.md): 40 at each workshop UI size, 27 at each starter-yard UI size, 25 frontier and 22 industrial. Each body benchmark also passes its 10 live pose/restore/count checks and real-freight CPU test. Player saves are untouched; fixtures use scratch paths under `Saved/WorkshopSlice` and `Saved/FleetScaling`.

```powershell
.\Scripts\verify.ps1 -Only build,tests,workshop,starter,frontier,gate -Compact
.\Scripts\profile_fleet.ps1 -SkipBuild -Render -Label body-old-1 -LegacyRobotBody
.\Scripts\profile_fleet.ps1 -SkipBuild -Render -Label body-new-1
.\Scripts\profile_fleet.ps1 -SkipBuild -Render -Label body-new-2
.\Scripts\profile_fleet.ps1 -SkipBuild -Render -Label body-old-2 -LegacyRobotBody
python .\Scripts\summarize_workshop.py
```

`Scripts/build_robot_assets.py` rebuilds only the owned body/material assets using Unreal's Python commandlet. Generated import source stays under `Saved/VisualPass/Source`; the six runtime assets are tracked. The body retains slot assignments through `StaticMesh.set_material` and a forced save. No external art is required for this mesh.

Next: use the new counters/trace to reduce moving wheel/component submission further, improve raw-ground grounding costs and budget route invalidations. Expand the foundation tool toward filled cells, better branch/split previews and larger connected-junction stress. Continue material wear, terrain/LOD and workshop composition against fixed moodboard views while keeping cargo/task readability.
