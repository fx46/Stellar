# Quarry environment comparison — 2026-11-15

RTX 5080 / Ryzen 7 9800X3D, Unreal 5.8.4 Development, hardware ray-traced Lumen, 1600×900 with -ForceRes and -RenderOffscreen. Same executable and fixed cameras; the drill is paused. A uses -noquarrydress, B enables the complete environment pass (terrain shaping, rock dressing, surface materials and two mounted work lights). Two warm-up processes precede three alternating A/B pairs.

Measured source: `081a48a`. Pre-launch GPU utilization was 0–1% for every measured run.

Each value is the median of three runs’ per-view percentiles. Times are milliseconds. This measures the added environment’s cost, not an optimization-only FPS gain.

| View | A frame p50 / p95 | B frame p50 / p95 | Frame p50 delta | A / B GPU p50 | GPU delta |
|---|---:|---:|---:|---:|---:|
| 01_daylight | 4.272 / 5.010 | 4.343 / 5.035 | 0.071 | 3.647 / 3.724 | 0.077 |
| 08_rock_contact | 4.016 / 4.732 | 4.067 / 4.745 | 0.052 | 3.126 / 3.244 | 0.119 |

Wall times vary between runs, especially in the third pair. Small wall-time differences should be read alongside the stability table; GPU timestamps are reported separately.

## Run stability

| Run | GPU before launch | Daylight frame p50 | Contact frame p50 |
|---|---|---:|---:|
| A1 | 1 %, 2902 MHz, 2331 MiB | 4.283 | 4.056 |
| B1 | 1 %, 2902 MHz, 2331 MiB | 4.343 | 4.054 |
| A2 | 1 %, 2895 MHz, 2316 MiB | 4.272 | 4.016 |
| B2 | 0 %, 2895 MHz, 2323 MiB | 4.316 | 4.067 |
| A3 | 0 %, 2895 MHz, 2318 MiB | 4.116 | 3.690 |
| B3 | 0 %, 2895 MHz, 2390 MiB | 4.441 | 4.215 |

Samples cover settled cameras, not streaming travel, startup, screenshot readback, cooked builds or lower-end hardware. The separate live gate exercises active drilling, hauling, real spoil storage, edits and save restoration. Saved terrain remains authoritative: the control flag does not undo a cut already present in a saved world.
