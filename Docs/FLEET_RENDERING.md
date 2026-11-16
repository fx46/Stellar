# Rendered fleet follow-up — 2026-11-15

Follow-up 2026-11-16: the [workshop/network slice](WORKSHOP_NETWORK.md) implements the first body-component reduction and records a new matched comparison at explicitly native rendering scale. The measurements below remain the historical pose-cache comparison.

The previously blocked [fleet GPU check](FLEET_SCALING.md) is now complete for the fixed overhead fixture. At **500 parked robots**, caching reduces median frame time from **14.18 to 4.35 ms**. Moving 500 robots still costs **18.39 ms on foundations** and **30.83 ms on raw ground**. GPU time on the moving foundations is about **3.44 ms**. The remaining bottleneck in this view points toward CPU presentation/scene updates.

## Conditions and method

Same binary (`1c0555d`), UE 5.8 Win64 Development, Ryzen 7 9800X3D, RTX 5080/621.14, D3D12 SM6. This is the Editor executable in game mode, not a cooked shipping build. Output is **1600 × 900**, offscreen, at the existing quality-group 3 settings. Logs confirm ray tracing enabled; Lumen/VSM configuration was preserved. VSync and dynamic resolution are disabled and the saved frame-rate limit is zero. Resolution quality is the engine default (`sg.ResolutionQuality=0`); actual internal resolution was not recorded, so these are output-resolution results rather than a verified native-resolution GPU budget. See [environment](fleet_rendering/environment.txt).

Cache **off → on → on → off**, with 100 then 500 robots in each run. All eight rendered launches passed the ≤5% idle-GPU guard (actual readings 0–1%). One attempt at the final off run stopped at 8% before rendering and was retried after returning to idle; it supplies no rendering samples. No builds ran during measurement.

Each scene uses the existing three phases, eight seconds each after at least three seconds of warmup/terrain settling. Screenshot readback and terrain/restore safety checks are outside measurement. Fleet simulation is paused: moving phases drive every robot root each frame. They deliberately stress presentation beyond the normal 10 Hz simulation cadence. The temporary decks are a presentation fixture, not a gameplay-built logistics network. The same camera includes the entire 25-column grid; screenshots were inspected for matching placement and visible robots.

## Results

Milliseconds, **disabled → enabled**. Entries are medians of the two per-run percentiles for each configuration; raw per-run values and maxima are retained. Two repeats establish a useful comparison, not a confidence interval. `moving` means raw edited terrain; `network_moving` means foundations. Wall time measures frame interval, GPU uses RHI timestamps, and pose is the CPU `UpdateHaulerVisuals` scope.

| Robots | Phase | Frame p50 | Frame p95 | GPU p50 | Pose CPU p50 |
|---|---|---:|---:|---:|---:|
| 100 | idle | 4.16 → 4.06 | 5.96 → 4.88 | 2.81 → 2.81 | 3.398 → 0.048 |
| 100 | moving | 7.38 → 7.32 | 9.15 → 9.08 | 2.87 → 2.87 | 4.399 → 4.419 |
| 100 | network_moving | 5.13 → 5.00 | 6.37 → 5.89 | 2.92 → 2.91 | 0.735 → 0.717 |
| 500 | idle | 14.18 → 4.35 | 16.56 → 4.96 | 2.95 → 2.92 | 13.501 → 0.217 |
| 500 | moving | 30.16 → 30.83 | 35.19 → 34.46 | 3.38 → 3.37 | 19.769 → 20.003 |
| 500 | network_moving | 18.01 → 18.39 | 20.11 → 20.78 | 3.43 → 3.44 | 4.562 → 4.692 |

At 100 parked robots, the pose CPU saving is mostly hidden by other frame work. At 500 parked robots it removes the dominant per-frame density tracing and materially improves frame time. Both moving phases change pose each frame, so cache-on/off costs remain similar. GPU times also remain similar; the pose cache is a CPU optimization.

For 500 robots moving on foundations, current median game-thread and render-thread counters are approximately **18.38 ms** and **13.25 ms**, against **3.44 ms** on the GPU. These counters overlap and may include waits; they must not be added together or treated as call-stack attribution. They support investigating component-transform submission and render-scene work next. The fixture still has **5,500 robot components**; that count does not equal draw calls. Draw-call counts and CPU call stacks were not captured here, so batching design needs that trace before an implementation claim.

Whole-device telemetry peaked at **5759 MiB** during the monitored runs, including startup and verification. That includes the desktop/other GPU allocations, is not phase-aligned, and does not isolate robot VRAM. GPU clocks vary under normal power management. The monitor began during the first 100-robot run; all subsequent launches are covered. Engine/process peak memory and per-pass GPU/memory attribution remain open.

![500 robots in the foundation movement fixture](fleet_rendering/500_foundations.png)

This grid is a performance fixture, not the intended opening composition or an art-quality milestone. Walking views, dense junction simulation, wider landscapes, underground lighting, higher/native resolutions and a packaged build still need their own budgets.

## Evidence and verification

[Per-run summary](fleet_rendering/summary.csv), [all frame/scope samples](fleet_rendering/samples.csv.gz), [GPU telemetry](fleet_rendering/gpu_telemetry.csv.gz), [source hashes](fleet_rendering/source_hashes.txt) and [recorded checks](fleet_rendering/checks.md). The full original CSVs, 24 screenshots and logs remain under `Saved/FleetScaling/render-*/presentation-*-render`. Zero/unavailable GPU samples are excluded from GPU percentiles; timing outliers remain. Frame and scope sampling differ by one boundary frame, which is retained and identified by the source column.

All eight scenes completed **10/10 live checks** each, covering count/component bounds, stationary terrain edits and rollback, occupied deck removal, foundation revision invalidation and scene restore. All 24 expected screenshots exist at 1600 × 900. Each of the four profiling invocations also passed the real-freight CPU scaling test. No game/source/config change is included in this follow-up; the prior 55-test/build/gameplay-gate results remain applicable.

Reproduce from the project directory on an idle GPU:

```powershell
.\Scripts\profile_fleet.ps1 -SkipBuild -Render -Label render-off-1 -DisablePoseCache
.\Scripts\profile_fleet.ps1 -SkipBuild -Render -Label render-on-1
.\Scripts\profile_fleet.ps1 -SkipBuild -Render -Label render-on-2
.\Scripts\profile_fleet.ps1 -SkipBuild -Render -Label render-off-2 -DisablePoseCache
```

## Next against the guide

Capture CPU scene-update call stacks and actual draw counts, then batch robot body/module/wheel updates while retaining readable cargo and task lights. Reduce raw-ground pose-query work and budget network revisions. In parallel, refine sockets, worn paint/metal, workshop service detail and terrain contact against fixed walking/planning moodboard views. Snapped foundation cells, route/reservation overlays and larger connected-junction stress remain the next network work. Use explicit internal-resolution captures when setting the GPU budget for higher visual fidelity.
