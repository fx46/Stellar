# Quarry environment pass — 2026-11-14

The [excavation frontier](FRONTIER_SLICE.md) now has stepped rock faces, chipped recesses, loose scree, gravel shoulders, more detailed rock surfaces and a visible spoil pile. This develops the same working site and retains its roads, loading bays, service access and existing cavern.

## Terrain and contact

The larger wall forms are actual editable terrain. Oriented subtractive box cuts make upper benches; smaller positive-only sculpt operations chip the exposed faces. The active cutter envelope, original cavern/ramp opening, working floor and walking-height observation spur remain clear. The new cut operation never fills existing air and has conservative rotated update bounds. Its enum value is appended, preserving existing operation values; saved worlds continue to store the existing sparse density/material edits.

Loose rock is concentrated at wall feet, on bench ledges and along graded road shoulders. It is derived scene dressing, using three reusable Nanite fragments. It does not own freight or add mineable inventory. Candidate positions are traced against edited ground and filtered against structures, roads, the drill and service access. Terrain edits invalidate affected anchors; unsupported fragments disappear. Loading restores visibility from the loaded terrain, including bringing fragments back when their support returns.

Two mounted, bounded, shadowless work lights serve the gallery and spoil-loading bay. The default sunlight and global haze settings are unchanged. Small rubble omits ray tracing and shadows and culls at 125 m. The separate spoil pile contributes shadows/ray tracing and culls at 320 m.

## Materials and spoil

The asset script bakes deterministic 512×512 grain/bedding/fissure normal and mask maps, two dedicated materials, and three weathered rock shapes. The terrain material retains the previous triplanar sampling structure, distance fade and cheaper ray-hit shading. Existing base terrain/rock assets remain available for the control scenario.

The spoil presentation reads the loading depot's actual **Stone** inventory. It shrinks as freight leaves, disappears at zero, and hides if its physical bin or supporting ground is missing. Its 70 fixed instances are reused; scale and visibility update only when the count changes. It represents the bin's fill state; it adds no storage capacity or resources.

The dressing uses **6 instanced batches**, with **477 ground candidates** plus the 70 stockpile instances. The machine/support kit uses 35 batches, for 41 combined. Presentation refreshes at 4 Hz; ground visibility is rechecked only after relevant terrain/layout changes. No terrain-detail work was added to the per-frame mesher path.

## Validation and performance

Both Editor and standalone Game Development targets build. **46/46 automation tests pass**, including source texture size/linear-data checks, Nanite reference scale and rotated subtractive-box behavior. The headless texture check uses source dimensions because NullRHI has no resident texture resource.

**21/21 live checks pass**, including actual drilling, hauling, smelting, conservation of **436/436 material units**, exact save restoration, edit-aware dressing, empty/filled spoil display, component budgets and an open-air spoil-inspection camera. [Live gate](quarry/gate_report.md). The verification script now rejects failed/incomplete automation logs even when Unreal exits with code zero.

An isolated performance comparison remains pending: the GPU read **98% busy before Unreal launched** and remained saturated after the comparison process closed. Two alternating pairs were completed before the contended run was stopped. The [baseline](quarry/contended_baseline.md) and [quarry](quarry/contended_quarry.md) diagnostics are retained, but cannot establish the added cost. Structural limits and live correctness checks passed; no clean FPS gain or regression is claimed.

## Rendered comparisons

The comparison uses the same executable, 1600×900 forced resolution, fixed cameras and paused drill. The control flag `-noquarrydress` omits this pass's authored benches/chips, dressing, dedicated terrain material and two new lights on a fresh start. Saved terrain remains authoritative; the flag does not undo a previously saved cut.

| Before | After |
|---|---|
| ![Daylight before](quarry/before_daylight.png) | ![Daylight after](quarry/after_daylight.png) |
| ![Gallery contact before](quarry/before_contact.png) | ![Gallery contact after](quarry/after_contact.png) |

![Quarry from the observation spur](quarry/valley.png)

![Real spoil storage beside the loading bin](quarry/spoil.png)

[Planning view](quarry/planning.png) · [Nine-view frame report](quarry/frame_report.md)

## Reproduce and remaining work

~~~powershell
.\Scripts\verify_frontier.ps1 -RebuildAssets
.\Scripts\compare_quarry.ps1 -Out Saved\QuarryComparison -Pairs 3 -IncludeGates
~~~

`build_quarry_assets.py` rebuilds only the project-owned quarry assets. `-frontierview=compare` captures the two fixed comparison views; `-frontierview=stockpile` runs actual excavation before capturing filled spoil storage. The comparison script warms both variants, alternates runs and records pre-launch GPU utilization when NVIDIA's sensor is available. Check contention and run stability before interpreting timings.

This is the first environment pass on the authored site. Coarse terrain shadow edges, broad geological colour transitions and material variety still need visual review. Excavation remains the authored 14 m plan; player-authored cut plans are the next gameplay step.
