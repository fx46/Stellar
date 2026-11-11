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
