# Workshop surfaces, close fleets and network editing — 2026-11-16

The small-robot loop now has a more distinct surface palette, a walking-distance fleet benchmark and practical editing of existing navigation spans. The robot remains 2.6 by 1.5 m, with the original six-component representation, real cargo and live wheel animation.

![Workshop surface and service floor](workshop_finish/workshop.png)

## Walking-scale surfaces

The owned material kit adds deterministic 512 px grain/roughness and detail-normal maps for industrial surfaces and sand. Paint and steel use restrained micro-relief, worn bevels and variation in roughness; service floors retain a rougher aggregate finish. Rubber has its own dark, rough material instead of sharing the concrete material. Small dust accents remain on low parts and upward faces. Detail fades before it can shimmer at distance, and Lumen ray hits keep the cheaper smooth-normal/tint path.

Floor perimeter skirts extend below the graded bed, improving exposed edge contact. All pieces remain in shared regional instance batches. There are no extra components per floor cell or robot. The existing service bench and robot sockets remain legible from walking distance. The normal opening still contains one paused robot, two physical depots and finite stock.

The [previous workshop](floor_areas/workshop.png) and [previous close robot](floor_areas/scale.png) use the same scene/camera setup as these captures. These are visual comparisons, not an isolated material performance experiment. The kit now distinguishes metal, rubber and aggregate more clearly; broad terrain/LOD transitions, localized hand-authored wear and richer lighting/composition remain future art work. The full moodboard is still the guide.

![Compact cargo robots](workshop_finish/robot.png)

## Edit connections and ramps

| Action | Control / behavior |
|---|---|
| Extend navigation foundations | **T**, **5**, click a start, then click to extend 6 m panels |
| Branch from an existing span | Aim at an interior socket on a clear span; the preview highlights the span that will split |
| Raise / lower a ramp end | **R / Shift+R**, or wheel up/down, in **0.25 m** steps while drawing |
| Align to an elevated endpoint | Aim near its socket; default panel mode matches its exact height |
| Switch panel / free spans | **B**; free spans retain the 4–64 m kit and manual height adjustment |
| Cancel the chain | **RMB** |

The preview projects the actual slab outline and endpoint rings through terrain that will be cut away. Amber highlights show inherited spans that will split; the footer shows the split count, cost and grade. Ramps still stop at **12%**. Excessive grades and occupied split spans turn red with an explanation.

A branch commit validates the current geometry, terrain, occupancy and payment before changing anything. Both inherited halves keep the existing centreline, width, lane count and one-way direction; the first half keeps the original stable ID. Only the new branch is charged and graded. Splits cannot leave pieces shorter than 4 m. Projected slab overlap, low crossing endpoints at mismatched heights, duplicate spans and unconnected mid-span crossings are refused. Put a new span's endpoint at a crossing to make a real junction. Floor areas continue connecting through their edge ports; generated internal floor corridors are not editable spans.

Splitting an occupied span waits until robots clear it. The guard also applies to stale previews at commit, so it cannot remove or replace a link under a robot. Branch dismantling retains the resulting split pieces; there is no automatic merge or arbitrary splitting of filled floor cells in this increment. Save payload versions are unchanged from the [floor-area slice](FLOOR_AREAS.md).

![An old span highlighted for a branch](workshop_finish/branch.png)

![Compact ramp preview rejects excessive grade](workshop_finish/ramp_compact.png)

## Nearby fleet performance

The new **20 / 50 robot** benchmark uses a 1.8 m eye-height camera. Every robot lies inside the existing 90 m wheel-animation range. The walking camera retains natural occlusion and frustum culling, so the GPU results do not represent fifty fully exposed robots filling the screen. All eight wheel instances per robot are checked while moving. Root movement and wheel rotation still run every presentation frame; animation rate, visibility range, robot geometry and component count are retained.

Wheel transforms now update once per wheel batch, reusing immutable local offsets, rather than reading/updating every instance separately. At 50 robots this reduces **400 individual transform updates and reads to 100 batch updates** per moving frame. The original loop remains available with `-legacywheelupdates` for a matched comparison.

Eight launches compare **old → new → new → old**, at 20 then 50 robots each time, using the same binary and original material set before the art pass. The saved [binary/material hashes](workshop_finish/wheel_comparison_inputs.txt) identify that comparison. Each launch requires three consecutive GPU utilization readings at or below 5%. No builds, asset imports or trace capture run during timing. Eight seconds per phase after warmup/terrain settling; screenshots and memory snapshots sit outside the timed interval.

UE 5.8 Development Editor in game mode, D3D12/SM6, Ryzen 7 9800X3D, RTX 5080 / driver 621.14, **1600 × 900 at 100% screen percentage**, existing Lumen hardware-ray-tracing/VSM settings. The simulation is paused and presentation uses shared oscillation, so this measures nearby rendering/animation and ground presentation costs; it does not simulate fifty robots sharing a junction. The separate live/fixed-step freight gates cover logistics correctness.

At 50 robots on foundations, wheel CPU p50 is approximately **0.13 → 0.07 ms**. Overall presentation CPU time also falls modestly; the frame remains dominated by other work, and these data do not establish a material GPU or whole-frame gain. Raw-ground pose queries remain a larger CPU cost. [Per-phase comparisons](workshop_finish/performance.md), [per-run percentiles and memory](workshop_finish/summary.csv) and [all frame/scope samples](workshop_finish/samples.csv.gz) retain outliers.

Two additional launches with the finished materials measure the current 20/50-robot budget. These are separate current-state observations, not an art-only A/B comparison. Their table is included in the performance report. Process memory includes the entire editor/world; it does not isolate robot memory or GPU VRAM. Packaged builds, higher resolutions, other hardware and larger connected sites need their own measurements.

![Fifty nearby animated robots](workshop_finish/nearby_50.png)

## Validation and reproduction

Both Win64 Development targets build; **60 automated tests pass**. New engine-free coverage verifies atomic splitting, stable identities, actual junction routing, both connection directions, one-way metadata, save/reload and refusal without partial changes. Existing twenty-robot edit/restore tests retain zero overlaps and all physical freight.

The new editing gate passes **16 checks at each UI size**, including real tool preview/commit, exact branch payment, stale occupied-draft refusal, paid height-adjusted ramps, automatic elevated endpoint matching, excessive-grade refusal, asynchronous save/grading, reload and a real robot delivery through the edited junction. Floor, workshop, starter, frontier and industrial regressions also pass. [Recorded checks and scope](workshop_finish/checks.md) retain the details. Gates use scratch paths; no player save is changed.

```powershell
# Rebuild materials after the base visual/body asset scripts.
$engine = 'C:\Program Files\Epic Games\UE_5.8\Engine'
& "$engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Stellar.uproject" -run=pythonscript -script="$PWD\Scripts\build_workshop_surfaces.py" -unattended -nullrhi
.\Scripts\verify.ps1 -Only build,tests,network,floors,workshop,starter,frontier,gate -Compact -Out Saved/WorkshopFinish/final
.\Scripts\profile_close_fleet.ps1 -Label wheels-old-1 -LegacyWheelUpdates
.\Scripts\profile_close_fleet.ps1 -Label wheels-new-1
.\Scripts\profile_close_fleet.ps1 -Label wheels-new-2
.\Scripts\profile_close_fleet.ps1 -Label wheels-old-2 -LegacyWheelUpdates
```

The evidence in `workshop_finish/` was packaged by a one-off `summarize_workshop_finish.py`, removed with the old verify scripts; it is in git history at commit b7a79e8. Re-running the timing matrix now uses the current materials; restore the recorded original material set to reproduce the earlier art state. The benchmark's old/new switch isolates wheel submission behavior within each chosen material set. Next: reduce raw-ground query cost, stress larger connected production layouts, and continue terrain/contact and localized wear against these fixed views.
