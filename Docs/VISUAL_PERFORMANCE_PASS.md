# Unreal visual and performance pass

Implemented November 8, 2026 in Unreal Engine 5.8.4. Native material graphs, Nanite static meshes, instance custom data, Single Layer Water, Unreal task workers and Insights scopes are used. Existing VSM/Lumen/SM6 settings are retained.

> **Note, 2026-11-09:** terrain fluids were later removed: the water material (`M_WaterHQ`),
> water meshing, the `05_water` and `water_detail` bench views, and the
> `Stellar.Visual.FluidSnapshot` / `Stellar.Visual.WaterScheduling` tests no longer exist.
> The measurements below were taken with water present and are kept as recorded.

## Changes

- Terrain: packed sand/stone textures, BC5 normals, slope blending, exposed-rock strata, triplanar mapping and distance fade. Primitive custom data retains texture phase across streamed nodes without losing planet-scale precision. Existing geology colors remain meaningful.
- Rocks: eight shared irregular Nanite shapes with instance geology tint. Placement runs on workers with immutable edit snapshots. Regional transforms preserve submillimetre precision far from the origin; stable instance IDs allow edited tiles to retire without corrupting neighboring tiles. Empty batches retire, and small pebbles skip shadows and distance-field lighting.
- Machinery and structures: a reusable beveled box with edge wear, roughness variation and existing emissive details. Small detail batches skip shadow casting; large silhouettes retain shadows.
- Dust: six instanced soft animated cards around each large-machine stand-in, with depth fade, distance culling and no collision/shadows/DF lighting. Drift is shader-driven.
- Water: Single Layer Water absorption/scattering and two animated ripple scales with continuous chunk coordinates. This shades the existing cellular simulation, rather than adding an ocean simulation.
- Water meshing: snapshot a 32-cell chunk plus halo, build up to four chunks per worker job, and upload at most two chunks or 0.8 ms per tick. A single upload can exceed that time budget. FIFO chunk scheduling and rotating region priority prevent busy sources from starving other updates. Epochs reject results from a restored world. Simulation remains on the game thread at its existing fixed rate.
- Gameplay Ctrl+S/Ctrl+L: worker serialization, compression, IO, validation and fluid solid-mask preparation. Save snapshots wait for committed edits/payout. Load holds input and retains the old world until validation and a safe commit. Snapshot copying and final actor/component updates still run on the game thread. Atomic replacement, backup recovery and old-save compatibility remain; synchronous helpers remain for scripting/tests.
- Sky: capture after the first terrain cut, then only on explicit sun changes. Ambient capture no longer continuously follows animated clouds.
- Lamp: tuned output/range so nearby cavern surfaces retain texture detail.

Owned assets live in `Content/Visual`. `Scripts/build_visual_assets.py` regenerates textures, meshes and material graphs with Unreal asset tools. The map is never recreated. Packaging explicitly includes `/Game/Visual` so assets loaded by native code are retained by the cooker. Source TGAs/OBJs go to `Saved/VisualPass/Source`; no external texture-library licensing dependency is introduced.

## Rendered comparison

RTX 5080 / Ryzen 7 9800X3D, 1600 x 900 Development game with unchanged rendering settings. Four seconds warm-up and eight seconds sampling per fixed view; screenshot readback is outside measurement. GPU durations use RHI timestamps. These single-run observations are not a statistical guarantee or lower-end hardware results.

| View | Before wall p95 ms | After wall p95 ms | Before GPU p50 ms | After GPU p50 ms |
|---|---:|---:|---:|---:|
| Eye height | 4.892 | 5.191 | 2.752 | 3.097 |
| Rock field | 4.955 | 4.972 | 2.592 | 2.944 |
| Planning | 4.842 | 4.814 | 2.074 | 2.321 |
| Cavern | 5.106 | 4.522 | 2.252 | 2.381 |
| Water/channel | 5.339 | 5.082 | 2.255 | 2.491 |
| Orbit | 4.613 | 4.441 | 2.354 | 2.545 |

The material upgrade costs 0.13–0.35 ms median GPU time. This is a visual upgrade with reduced resource duplication and background work, not an across-the-board average-FPS increase. Maximum sampled frames fell from 13–18 ms to 6–7 ms in five views; water remained about 17.5 ms. Cavern A/B was captured before the final lamp adjustment; separate final-lamp evidence is retained. The optional prefilled water close-up is excluded from this comparison.

Raw frames/reports/traces remain under `Saved/VisualPass/Before`, `Final`, `Before.utrace`, and `Final.utrace`; selected evidence is in `Docs/visual_pass`.

## Lighting limit

Mesh-distance-field visualization shows static objects but no editable terrain/cavern surface. Runtime procedural terrain does not provide the fields needed by software Lumen, so indirect lighting remains dependent on screen traces and the current direct/sky lighting. Hardware ray tracing was not enabled globally: frequently remeshed terrain needs a separate GPU compatibility and update-cost pass. The helmet lamp remains necessary. Terrain GI is not solved by this pass.

### Hardware ray-traced Lumen trial, 2026-11-10

Procedural mesh components enter the ray tracing scene by default (`r.RayTracing.Geometry.ProceduralMeshes=1`), so the streamed chunks themselves are traced, at whatever octree LOD they are resident. Nanite cannot help here: the Nanite builder is an editor-only module. The terrain has no Lumen cards, so it needs hit lighting (`r.Lumen.HardwareRayTracing.LightingMode=1`). `M_TerrainHQ` and `M_Rock` now route ray hits through a `RayTracingQualitySwitch` (vertex tint, smooth normal, roughness 0.9), skipping the triplanar detail, which needs screen derivatives.

Tested with command-line overrides only; the project config is unchanged:
`-ini:Engine:[/Script/Engine.RendererSettings]:r.SkinCache.CompileShaders=True,...:r.RayTracing=True,...:r.Lumen.HardwareRayTracing=True,...:r.Lumen.HardwareRayTracing.LightingMode=1` (ray tracing refuses to start without the skin cache shaders).

Visual bench GPU p50 in ms (1600 x 900, RTX 5080):

| View | software Lumen | HWRT, hit lighting | HWRT, terrain excluded | HWRT + cheap hit material |
|---|---|---|---|---|
| 01_eye | 2.96 | 3.21 | 3.11 | 3.23 |
| 02_rock_field | 2.79 | 3.05 | 2.93 | 3.05 |
| 03_planning | 2.18 | 2.62 | 2.53 | 2.62 |
| 04_cavern | 2.37 | 2.70 | 2.52 | 2.69 |
| 06_orbit | 2.61 | 2.72 | 2.74 | 2.74 |

- Cost: +0.1 to +0.45 ms GPU. Tracing the terrain itself is 0.1 to 0.2 ms of that (the "terrain excluded" run). Wall-clock frame times barely move because the frame is CPU-bound.
- The cheap hit material made no measurable difference in these views. It stays because it is free and keeps derivative-dependent code out of hit shaders.
- What it buys: with the terrain traced, the sky light that leaked through the rock into the cavern view (lower-left corner) is gone. Excluding the terrain brings the leak back. In the open daylight views the difference is subtle.
- Remeshing: a clean `-trial` run with HWRT (travel, digging, save and reload) measured whole-trial p50 4.31 / p95 6.10 / p99 7.75 ms against 4.43 / 6.39 / 7.65 ms without it, and passed every check. An earlier HWRT trial was much worse (p95 11.2, p99 17.7 ms, the 25 km stop failing at 16.7 ms). That run was the first on a cold ray tracing shader cache, with another editor process running, and it did not reproduce.
- Not yet adopted as the project default. Shipping it means adding the four settings above to `DefaultEngine.ini`. GPUs without ray tracing support should fall back to software Lumen, which is today's look; that fallback has not been tested here.

## Reproduction

Run from `C:\Projects\Stellar`:

```powershell
$ue = 'C:\Program Files\Epic Games\UE_5.8\Engine'
& "$ue\Build\BatchFiles\Build.bat" StellarEditor Win64 Development "-Project=$PWD\Stellar.uproject" -WaitMutex -NoHotReloadFromIDE
& "$ue\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Stellar.uproject" -run=pythonscript "-script=$PWD\Scripts\build_visual_assets.py" -unattended -nosplash -nullrhi
& "$ue\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Stellar.uproject" '-ExecCmds=Automation RunTests Stellar' '-TestExit=Automation Test Queue Empty' -unattended -nosplash -nullrhi
& "$ue\Binaries\Win64\UnrealEditor.exe" "$PWD\Stellar.uproject" -game -windowed -ResX=1600 -ResY=900 -unattended -nosplash -nosound "-visualbench=$PWD\Saved\VisualPass\Recheck" '-trace=cpu,gpu,frame,bookmark' "-tracefile=$PWD\Saved\VisualPass\Recheck.utrace"
& "$ue\Binaries\Win64\UnrealEditor.exe" "$PWD\Stellar.uproject" -game -windowed -ResX=1600 -ResY=900 -unattended -nosplash -nosound -triallaps=8 "-trial=$PWD\Saved\VisualPass\Traversal"
```

Use `-benchview=04_cavern` for the lamp, `-benchview=water_detail` for an explicitly prefilled basin close-up, and `-lightingdiagnostics` to append Lumen Scene and mesh-distance-field views. Graph creation may emit temporary compiler warnings before connections are complete; saved materials are checked in a fresh rendered game for actual failures.

New regressions cover fluid snapshot sampling/halo/topology/immutability, stable rock IDs and distant precision, stale result rejection, Nanite settings and material availability. Save transaction coverage exercises the asynchronous gameplay API.

## Validation results

All 20 Stellar automation tests passed after the final queue change, including `Stellar.Visual.WaterScheduling`, which continuously re-dirties chunks and checks that all chunks in both regions are serviced. Editor and standalone Game Development Win64 builds passed. The game-target check caught an editor-only Nanite inspection in the asset test; that inspection is now guarded by WITH_EDITOR. A full packaged/cooked build has not been exercised.

The eight-lap rendered traversal passed every existing gate: worst per-stop p95 5.8 ms, final-lap memory increase at most 17 MB, resident terrain components stable at 2,939 and cached surface nodes at 24,076. Whole-trial p50/p95/p99 were 4.55/5.93/7.71 ms. The 2,121.5 ms maximum is the synchronous test-only clear of the entire edit world, which rebuilds fluid solids; screenshot readback reached 473.3 ms. These outliers are included in the raw overall report rather than hidden.

| Phase | p95 frame ms | Maximum frame ms | Operation duration |
|---|---:|---:|---:|
| Async save | 8.29 | 8.63 | about 0.21 s |
| Async load | 6.82 | 9.46 | about 3.13 s |
| Travel | 5.89 | 12.09 | multiple stops |
| Digging | 6.13 | 11.98 | multiple edits |
| Revisit | 5.88 | 21.61 | multiple laps |

The earlier synchronous load reached 1,053 ms in a frame. Loading now keeps rendering responsive, but input remains held until the operation finishes. The eight-lap run preceded the final water-queue fairness adjustment; that adjustment was separately built and covered by the final automation suite and water preview. See [full traversal report](visual_pass/traversal_eight_laps.md).

![Surface before](visual_pass/before_eye.png)

![Surface after](visual_pass/after_eye.png)

![Final lamp](visual_pass/cavern.png)
The final water preview rendered without material compiler failures. It fills open basin cells beneath a fixed level; solid cells are skipped rather than displacing extra water upward. The 18 generated visual assets total about 1.4 MB on disk.

![Native water preview](visual_pass/water.png)

### Hardware ray-traced Lumen as the default, 2026-11-12

**Outcome: the default.** A first eight-lap trial with the settings below failed the memory
levelling gate (+76 MB in the last lap against 50; the same build with `-noraytracing` levelled off at
+14 MB), so the default was briefly reverted. The follow-up below found no ray tracing growth: that run
had one +52-68 MB step in process memory at lap 7's far-side stop and was flat before and after it,
and the gate compares lap 8 with lap 7 stop by stop, so the single step failed four stops.

Measured with `-trialmemdiag` (new: at each lap's memory sample the trial runs
`D3D12.DumpRayTracingGeometries 3` and `rhi.DumpMemory`), 12 laps with HWRT:

| Stop | RT geometries | RT geometry total | RT acceleration structure memory | vertex / index buffers |
|---|---:|---:|---:|---:|
| start site | 1,061 | 121.4 MB | 169 MB | 73 / 28 MB |
| 25 km | 1,209-1,214 | 140.3-140.7 MB | 188-189 MB | 80 / 32 MB |
| 120 km | 1,221 | 136.4 MB | 184 MB | 78 / 31 MB |
| 400 km | 1,519 | 169.0 MB | 217 MB | 91 / 38 MB |
| far side | 1,509 | 176.3 MB | 224 MB | 94 / 40 MB |

Every value is the same at its stop in every lap from 2 to 12: the procedural mesh sections' BLASes are
freed with their scene proxies (pooled components hold none after `ClearAllMeshSections`), and nothing
accumulates. Process memory rose to about 4,188 MB by lap 6 and then wandered 4,158-4,196 MB with no
trend (+8 MB from lap 6 to lap 12); the gate passed at +16 MB. A second eight-lap HWRT run passed at
+8 MB. HWRT process memory sits about 150 MB above software Lumen (CPU-side ray tracing state) and
jitters a little more between laps, so the 50 MB gate can catch an occasional allocator step.

Both follow-up runs overlapped other sessions (builds and short game runs in the same checkout), so
their frame times (worst stop p95 20.5 and 14.1 ms) are not valid; the clean eight-lap HWRT run above
had a worst stop p95 of 5.8 ms and whole-trial p50 / p95 / p99 4.50 / 6.25 / 7.80 ms. Memory is the
trial process's own and the ray tracing accounting is exact, so those numbers stand. With the settings
back in `DefaultEngine.ini`, the log shows "Ray tracing is enabled" and the cavern view keeps the
leak fix.

The four settings from the trial above were put in `Config/DefaultEngine.ini` for this check. GPUs or RHIs without
ray tracing fall back to software Lumen on their own: the D3D12 adapter reports no ray tracing
support, `r.RayTracing` is ignored ("Ray tracing is disabled. Reason: not supported by current RHI"),
and Lumen uses its software path. That path was tested with `-noraytracing`, which takes the same
adapter branch as an unsupported GPU: the game runs, and its frame times and cavern image match the
software Lumen build from before.

Rechecked now that the dust haze (volumetric fog) exists. Single-view visual bench runs
(`-benchview=`) on one build, each pair taken back to back with no other Unreal or build process
alive (1600 x 900, RTX 5080; the full bench crashed in the planning view on another worker's
unfinished structure code, so views ran one at a time):

| View | HWRT wall p50 / p95, GPU p50 (ms) | `-noraytracing` wall p50 / p95, GPU p50 (ms) | GPU cost |
|---|---|---|---:|
| 01_eye | 4.21 / 5.10, 3.39 | 3.93 / 4.77, 3.21 | +0.18 |
| 04_cavern | 3.85 / 4.76, 2.68 | 3.36 / 4.20, 2.35 | +0.33 |
| 06_orbit | 3.70 / 4.56, 2.89 | 3.49 / 4.24, 2.80 | +0.09 |

The costs match the 2026-11-10 trial (+0.1 to +0.45 ms); volumetric fog adds no interaction worth
measuring. The cavern keeps the fix: with ray tracing the lower-left corner is black, and with
`-noraytracing` the sky-lit leak through the rock comes back.

A 2-lap `-trial` with the new default passed every check: whole-trial p50 / p95 / p99 4.21 / 6.26 /
7.84 ms (2026-11-10: 4.31 / 6.10 / 7.75 with HWRT, 4.43 / 6.39 / 7.65 without), worst per-stop p95
5.9 ms, resident terrain at most 3,338 nodes / 3.28 M triangles. Process memory ended near 4.0 GB,
against about 3.8 GB in the November 8 eight-lap run; ray tracing structures likely account for part
of it. Two laps cannot evaluate the memory levelling gate, which needs a third lap.

### "[VSM] Non-Nanite Marking Job Queue overflow", 2026-11-12

The warning showed in the `15_golden_hour_machines` and `17_walking_factory` shots. Its source is
`VirtualShadowMapBuildPerPageDrawCommands.usf`: a non-Nanite instance whose shadow covers more than 8
pages in a clip level becomes a "large" marking job, queued so a whole thread group can share it.
The queue holds twice the group size; jobs past that are marked serially by their own thread
instead. Output is identical, only that pass gets slower. With a low sun every streamed terrain
node (about 1,100, all non-Nanite procedural mesh sections) casts a long shadow across many pages
in many clip levels, so the queue overflows.

Timing from the screen messages: shot 15 (low sun) reports the overflow "0 seconds ago"; shots 16
and 17, back under the afternoon sun, report 3 and 6 seconds ago, so the overflow happens only
while the sun is low (the message stays on screen for 10 seconds). Total GPU time in the low-sun
view was 3.46 ms, between 3.35 and 3.68 ms for the neighbouring views without overflow (`stat unit`
in the same tour run). `r.Shadow.Virtual.NonNanite.IncludeInCoarsePages=0` did not stop it.

Decision: no measurable cost and correct shadows, so the on-screen message is turned off
(`r.Shadow.Virtual.AllowScreenOverflowMessages=0` in `[SystemSettings]`); it was covering the
screenshot tours. Overflows are still logged once per type as LogRenderer warnings. The real lever
is fewer, larger or Nanite terrain primitives: the terrain draw-count work in the backlog.

## Quick A/B benchmark, 2026-11-12

`-quickbench=<dir>` measures about 26 s in three phases and quits (about 45 s with editor start):
`site` (8 s at rest at eye height on the start site), `travel` (12 s of free camera at 150 m over
the ground at 250 m/s, so terrain keeps streaming and remeshing) and `far` (6 s at rest where the
flight ends, after the terrain settles). `report.md` gives p50 / p95 per phase for the wall frame
and the game, render, RHI and GPU thread times; `frames.csv` holds every frame.

`Scripts/quick_ab.ps1 -A <other checkout>\Stellar.uproject -B .\Stellar.uproject -Out <dir>` runs
the two builds alternately (three pairs by default, about 4.5 minutes) and prints each run and the
median of runs per side (`Scripts/quick_summary.py`). Same-build runs differ by about 0.1-0.2 ms,
so three pairs resolve about 0.1 ms; runs from different sessions can differ by 0.5 ms, which is
how the "frame time regression" of 160c191 turned out to be drift. Close GPU-heavy applications
first: a game left running made every timing run that afternoon two to four times slower.

Current build against 160c191, ray tracing on (median of three runs, ms):

| phase | 160c191 frame / game / render / RHI / GPU | current frame / game / render / RHI / GPU |
|---|---|---|
| site | 4.83 / 1.28 / 4.83 / 2.30 / 3.55 | 4.73 / 1.30 / 4.71 / 2.23 / 3.56 |
| travel | 5.26 / 1.24 / 5.26 / 2.17 / 2.78 | 5.18 / 1.26 / 5.19 / 2.08 / 2.76 |
| far | 4.41 / 1.25 / 4.38 / 2.20 / 3.05 | 4.40 / 1.32 / 4.39 / 2.20 / 3.06 |

The frame is render-thread bound: render thread time tracks the wall frame in every phase.

## Terrain sections on the static mesh path, 2026-11-12

Profile (Insights trace of a `-quickbench` run, timers exported with
`UnrealInsights -OpenTraceFile=... -ExecOnAnalysisCompleteCmd="TimingInsights.ExportTimerStatistics ..."`):
the render thread spends about 4.0 ms a frame in scene rendering, the frame's bound. With ~1,100
terrain sections as `UProceduralMeshComponent`s (dynamic relevance), per frame across threads:
generating dynamic mesh draw commands 0.76 ms, per-primitive dynamic work 0.61 ms, shadow
`GatherDynamicMeshElements` 0.41 ms (render thread), dynamic ray tracing instance gathering
0.38 ms, dynamic GPUScene uploads 0.27 ms. The rest of the render thread is Lumen (screen probe
gather ~1.0 ms, scene update ~0.5 ms), primitive updates ~0.6 ms, view visibility ~0.5 ms and post
processing ~0.4 ms.

`UTerrainSectionComponent` replaces the procedural mesh components. A section's vertex/index
buffers and vertex factory live in shared render data built while the cut is staged; its proxy
has static relevance, so its mesh draw commands (main, depth, shadow passes) are cached when it
enters the scene instead of rebuilt every frame. A hidden primitive gets no proxy, so staged
sections stay hidden while their buffers upload and the swap only creates proxies over ready
buffers; the whole cut still switches in one frame (no holes). Wireframe and rich views use a
dynamic fallback. Ray tracing stays per frame but uses the proxy's uniform buffer, not one
allocated per section per frame as the procedural mesh did.

Quick A/B, base bc82c6c against the static path, ray tracing on, before any other GPU load (runs
A2, A3 against B2, B3; A1 overlapped a build and is excluded), mean of the two runs' p50, ms:

| phase | base frame / render / RHI | static path frame / render / RHI |
|---|---|---|
| site | 4.89 / 4.87 / 2.31 | 4.66 / 4.64 / 2.07 |
| travel | 5.26 / 5.26 / 2.14 | 4.89 / 4.82 / 2.02 |
| far | 4.52 / 4.50 / 2.28 | 4.36 / 4.35 / 2.08 |

About 0.2-0.4 ms off the render thread (4-7 %) and 0.1-0.25 ms off the RHI thread.

Tried and reverted: caching the terrain's ray tracing instances (static relevance in ray tracing,
a one-LOD geometry group per section). The cavern's sky light leak came back, so the sections were
missing from the ray tracing scene; static instance caching probably expects primitives that never
move, and pooled sections are repositioned. Registering the groups also raised an on-screen
warning that always-resident ray tracing geometry exceeds 20 % of its 400 MiB budget (~130 MiB).

### Rougher terrain field (6e2431c), quick A/B, 2026-11-12

The same build with and without the terrain-forms commit, three alternating pairs, ray tracing on,
quiet machine (median of runs, ms; settle: seconds for the terrain to go idle after the flight):

| phase | without: frame / render / GPU | with: frame / render / GPU |
|---|---|---|
| site | 4.12 / 4.08 / 3.40 | 4.11 / 4.07 / 3.39 |
| travel | 4.46 / 4.39 / 2.65 | 4.73 / 4.71 / 2.76 |
| far | 3.97 / 3.94 / 2.96 | 4.05 / 4.01 / 2.96 |
| settle | 2.22 s | 2.70 s |

No cost at rest; while streaming, about +0.3 ms of render thread (more surface and sections) and
about 0.5 s longer to catch up, from the extra noise layers sampled per voxel corner.

Eight-lap trial of the combined build (784e0db: static terrain path, rougher field, milestone 1
chain), ray tracing on, quiet machine: every check passes. Whole trial p50 / p95 / p99 4.41 / 6.15 /
7.68 ms, worst per-stop p95 5.8 ms, memory levels off (+19 MB in the last lap), resident terrain at
most 3,914 nodes / 3.31 M triangles (budget 4,000 / 4.5 M; the rougher field brings it closer).

## Fewer terrain sections and resident nodes, 2026-11-13

**What the node count was made of.** The residency budget counts the nodes in the cut (`NumNodes`),
and that included every selected node that meshed to nothing. The height bounds are conservative, so
around the rougher ground (6e2431c) most selected nodes "may hold" surface and are empty: at the
eight-lap trial's worst stop, 3,917 nodes but only about 1,470 sections in use. A cut of a rough
direction measured offline: about 4,000 selected nodes, 1,700 with triangles. Each empty node was
also meshed again (density sampled at 33^3 corners) every time it re-entered the cut.

**Empty nodes leave the cut.** A node that meshes to nothing with no edit in reach
(`VersionIn(ReadBox) == 0`) is remembered (`FPlanetTerrain::RememberEmpty`, a bounded set) and left
out of later cuts until an edit reaches it. Transition masks are still computed against the whole
selection, so no neighbour's mesh changes: every tour shot has exactly the triangles it had before,
with 20-25% fewer resident nodes at the start site (1,070 instead of 1,416 at `01_eye`).

**Section buffers are filled on workers.** The job now packs each mesh into the vertex buffers'
format (`FTerrainMeshPart`: float positions, packed tangent basis exactly as `FDynamicMeshVertex`
packs it, colours) and fills the section's CPU-side buffers; the game thread only starts the upload
(`SetSectionData`). Doubles (`FVector`) are gone from the upload path.

**Merging coarse nodes into shared sections.** Nodes of level 3 and up (64 m and larger, 128 m away
and farther) are drawn merged: the meshed siblings under one parent share one section, rebuilt on a
worker from kept node meshes when one of them changes, and swapped in with the rest of the cut (no
holes). The group's origin is its parent's corner, so the material's world-aligned texturing
(`NodeOrigin` plus local position) is continuous. Kept meshes cost about 47 MB of CPU memory. At the
start site: 465 sections instead of 1,022 (the per-node count with empty nodes skipped).
`-terraingroupmin=<level>` and `-terraingrouplevels=<n>` change it; `-terraingroupmin=99` turns
merging off.

Quick A/B, three alternating pairs, ray tracing on (median of runs, ms; other sessions' builds
interrupted some runs, marked unclean by the script; GPU times are the steadiest under that):

| comparison | site frame / render / GPU | travel frame / render / GPU | far frame / render / GPU | settle |
|---|---|---|---|---|
| base 0009052 | 4.39 / 4.36 / 3.41 | 4.70 / 4.66 / 2.60 | 4.07 / 4.05 / 2.92 | 3.17 s |
| merging off (empty skip, worker fill) | 4.36 / 4.31 / 3.40 | 4.61 / 4.62 / 2.60 | 3.97 / 3.94 / 2.92 | 3.39 s |
| merging off, same binary | 4.46 / 4.43 / 3.42 | 5.05 / 5.08 / 2.60 | 4.22 / 4.20 / 2.92 | 3.46 s |
| siblings from level 3 (default) | 4.35 / 4.30 / 3.43 | 5.11 / 5.01 / 2.57 | 4.28 / 4.25 / 2.92 | 3.44 s |

Grandparent groups (up to 64 nodes) were worse: against the base, +0.2 ms GPU at the site, +0.14 at
the far stop and +0.3 ms frame at rest, and the VSM marking overflow fired from the first frame;
from level 6 only, still about +0.1 ms GPU in every phase. Larger bounds cull worse (frustum,
occlusion, and per-page culling in the virtual shadow maps), so more triangles are rasterised than
the fewer draws save. Sibling groups cost no GPU time; the frame-time differences above are within
run-to-run noise, so the merge is a section-count change (draws, ray tracing instances, proxies),
not a measured frame-time win on this machine. Settle times (3.1-3.5 s) did not change measurably.

The VSM non-Nanite marking overflow still shows at low sun (`15_golden_hour_machines`), as in earlier
tours. Fewer, larger non-Nanite sections do not remove it; Nanite terrain would.

Eight-lap trial (sibling groups from level 3, ray tracing on): every check passes. Resident terrain at
most 1,503 nodes / 3.31 M triangles (was 3,914 / 3.31 M: the budget of 4,000 now has wide margin),
memory levels off (+24 MB in the last lap), process memory about 3.3 GB at the last lap (was about
3.5 GB). Its frame times (p50 / p95 / p99 4.89 / 8.77 / 16.94 ms) and first-visit streaming times are
not comparable: other sessions' builds and a game ran during it. One-lap trials of the base and this
build, alternating under the same load, streamed in faster with this build at every stop (25 km 4.8
vs 6.5 s, 120 km 2.9 vs 3.3 s, 400 km 5.3 vs 6.3 s, far side 8.7 vs 11.4 s; means of two runs each):
empty nodes are no longer meshed again, and the game thread no longer converts vertices.

Clean eight-lap trial of the combined build (5d4dd00: these sections plus ambient audio and the
milestone 2 lanes; ray tracing on, `-nosound`, quiet machine apart from two idle Minecraft servers
using about 0.4 of a core): every check passes. Whole trial p50 / p95 / p99 4.48 / 6.18 / 7.65 ms
(784e0db: 4.41 / 6.15 / 7.68, equal within session drift), worst per-stop p95 6.0 ms, resident terrain
at most 1,503 nodes / 3.31 M triangles, memory levels off (+6 MB in the last lap). Process memory
at the last lap is about 3.5 GB, so the 3.3 GB of the loaded run above was not confirmed: the kept
node meshes (about 47 MB) and the smaller cut roughly cancel. First-visit streaming: 25 km 4.25 s,
120 km 2.41 s, 400 km 4.27 s, far side 7.33 s.
