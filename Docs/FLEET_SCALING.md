# Compact fleets: CPU scaling and traffic — 2026-11-15

Follow-up 2026-11-16: the [workshop/network slice](WORKSHOP_NETWORK.md) adds the detailed six-component body, 6 m panels, route/held-zone overlays, contested-junction recovery and further rendered performance measurements. The original CPU measurements below are retained.

Small cargo robots now use a **2.8 × 1.6 m padded traffic footprint** instead of the old 6 × 2.5 m truck envelope. Stationary presentation reuses a ground pose until its inputs change, and route search uses a minimum-cost heap. This supports the small-robot foundation-network direction without changing the visual kit or save format.

The strongest measured gain is parked robot presentation: at 500 robots, the measured CPU scope falls from **14.2571 ms to 0.0533 ms**. This is a CPU-only fixture with rendering disabled. It is not a frame-rate or GPU claim. Moving 500 robots across raw edited ground still costs about **17 ms** in that scope and needs further work.

## Scope and method

UE 5.8, Win64 Development, Ryzen 7 9800X3D, RTX 5080 (driver 621.14). CPU tests ran without our builds running. Other machine load was not controlled; the GPU was 98–99% busy during this original CPU pass. The subsequent [idle-checked rendered A/B follow-up](FLEET_RENDERING.md) is now available. The gameplay gates below remain functional checks.

Two separate fixtures avoid confusing simulation with presentation:

- **Real freight simulation:** 100/500 independent parallel depot pairs and links, 44 m depot separation, one robot per pair, 400 iron ore at each source. Three repeats, 600 fixed 0.1 s ticks (60 simulated seconds), then an unrelated link edit and a real fleet serialize/deserialize. Both versions complete 300/1,500 deliveries with all 40,000/200,000 freight units conserved. These are independent corridors, not a shared congested interchange. Actor creation/rendering is excluded.
- **Real robot presentation:** 100/500 complete visual hierarchies on edited starter-yard ground; simulation paused. Three eight-second phases after warmups: stationary, every-frame raw-ground movement, and the same movement on navigation foundations. The fixture drives roots directly, outside the timed scope. The same binary runs once with caching disabled and once enabled. These paired runs show the scope's cost; they are not repeated statistical trials. A robot still has 11 components: 1,100/5,500 total.

## Simulation and routing

Milliseconds; each entry is the median of three per-run p50 values. Network edit and restore each contain one timed tick per run. The baseline is parent `70ba1df` with the benchmark instrumentation; current also includes the compact traffic profile, so this table measures the combined change rather than isolating the heap alone. Restore rows time the first tick after deserialization, not disk I/O or deserialization itself.

| Robots | Phase | Baseline ms | Current ms |
|---|---|---:|---:|
| 100 | Cold graph/routes | 0.1621 | 0.1654 |
| 100 | Steady tick | 0.0258 | 0.0251 |
| 100 | Network edit | 0.3917 | 0.3514 |
| 100 | Restore routes | 0.3729 | 0.3361 |
| 500 | Cold graph/routes | 2.3556 | 2.2215 |
| 500 | Steady tick | 0.1392 | 0.1329 |
| 500 | Network edit | 7.3225 | 6.0040 |
| 500 | Restore routes | 7.2179 | 6.1207 |

At 500 units, a network revision still takes about 6 ms. Linear endpoint searches and synchronous route rebuilds remain candidates for indexing/budgeting. The raw [baseline](fleet_scaling/baseline3_cpu.csv) and [current](fleet_scaling/final-on_cpu.csv) records include p95/max and freight counts; single-tick phases do not have a meaningful within-run percentile distribution.

## Presentation cache A/B

Milliseconds, **p50 / p95 of `UpdateHaulerVisuals` CPU time**, with `-nullrhi`. Renderer/RHI/GPU counters are unavailable in this mode and are excluded from this table/evidence. Moving phases intentionally change every robot's position every frame; normal simulation updates at 10 Hz.

| Robots | Phase | Cache disabled | Cache enabled |
|---|---|---:|---:|
| 100 | Parked, raw ground | 2.5615 / 3.8414 | 0.0133 / 0.0218 |
| 100 | Moving, raw ground | 2.9995 / 4.3740 | 2.9954 / 4.3192 |
| 100 | Moving, foundations | 0.4540 / 0.6551 | 0.4525 / 0.6410 |
| 500 | Parked, raw ground | 14.2571 / 18.6305 | 0.0533 / 0.0928 |
| 500 | Moving, raw ground | 16.6535 / 21.8183 | 16.9936 / 22.0403 |
| 500 | Moving, foundations | 2.6368 / 3.4890 | 2.6037 / 3.4507 |

On settled raw ground the cache removes 100/500 density traces per frame. Moving raw-ground robots still trace each frame, so that worst case is essentially unchanged. Foundations use their known deck height and make no density traces; the roughly 2.60 ms result at 500 includes component-transform work. It does not demonstrate that rendering 5,500 components is affordable.

The cache depends on position, heading, terrain edit version, foundation revision and planet transform. Terrain rollback, foundation placement and scene restore invalidate poses. Wheel motion, cargo fill and task lights keep updating independently. Removing a robot clears its entry; restored IDs cannot inherit an old pose. `-nofleetposecache` provides a same-binary comparison.

Evidence: [aggregate presentation data](fleet_scaling/presentation_summary.csv), [all CPU scope samples, gzip CSV](fleet_scaling/presentation_samples.csv.gz), and [hashes of original scratch CSVs](fleet_scaling/source_hashes.txt). Timing outliers are retained in the samples. The first sample at a phase boundary can reflect the preceding frame because the automation driver and actor tick collect at different points in the frame.

## Traffic and saved games

The rendered body remains 2.6 × 1.5 m. `CargoRobotTraffic` centralizes padded length **2.8 m**, width **1.6 m**, standing gap **1 m**, stop margin **1.75 m** and minimum waiting lane **4.5 m**. Following, oriented collision checks and occupied-foundation removal use the compact profile. Junction radii remain **3.5–8 m**, with conservative vehicle reach **2.75 m** (simple joints use 2.5 m). Foundation width remains **6 m**. This is one cargo-robot profile, not a mixed heavy/light fleet system.

Saved positions, cargo and programs remain intact; route/reservation state already rebuilds after load. No save-version bump or relocation is introduced. A genuine HAUL v1 queue fixture verifies exact initial positions, boarded cargo, no body overlap, delivery and freight conservation on every tick. Existing following, crossings, turning, short-lane reserve-through, occupied-junction restore, deadlock detection and recovery checks remain. The deadlock fixture now uses a 12 m triangle because the old 18 m one can accommodate the smaller robots. A 10 m arm now fits them; a 6 m arm still requires reserve-through.

## Verification and reproduction

Editor and Game Win64 Development builds pass. Verification results are recorded in [checks](fleet_scaling/checks.md). Scratch saves, images and original logs are under `Saved/FleetScaling`; no player save is overwritten. This is not a cooked-build claim.

From the Unreal project directory:

```powershell
.\Scripts\profile_fleet.ps1 -Label cache-off -DisablePoseCache
.\Scripts\profile_fleet.ps1 -SkipBuild -Label cache-on
.\Scripts\verify.ps1 -Only starter,frontier,gate -Compact
```

The profiler defaults to CPU-only, checks test and completion markers, and runs 100 then 500 robots. The CPU scaling test is `Stellar.Benchmark.FleetScaling`. For rendering use `-Render`; the runner requires prelaunch GPU utilization ≤5% and saves the reading. Run matched off/on compositions on an idle GPU before drawing GPU conclusions. The [rendered follow-up](FLEET_RENDERING.md) now records repeated off/on comparisons and screenshots.

## Next against the moodboard

1. The [rendered 100/500 comparison](FLEET_RENDERING.md) is complete for the overhead fixture. Next capture CPU scene-update call stacks, actual draw counts and phase-specific memory, then batch robot body/module updates. Keep wheel/cargo/task readability.
2. Exercise connected junctions under larger competing fleets, then budget route invalidations and reduce raw-ground pose work. The independent-cell throughput result does not establish junction throughput.
3. Add snapped foundation cells and optional route/reservation overlays; retain panelled industrial surfaces. Refine robot sockets, paint/metal wear, workshop materials and terrain/LOD transitions using fixed walking/planning views against the moodboard. These visual goals remain open.
