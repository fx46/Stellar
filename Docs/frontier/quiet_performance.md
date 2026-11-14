# Quiet frontier performance check — 2026-11-14

RTX 5080 / Ryzen 7 9800X3D, Unreal 5.8.4 Development, hardware ray-traced Lumen, 1600×900 forced with -ForceRes. Same executable and camera path. A disables the authored frontier (-nofrontier); B includes it. Three pairs ran in order A1 B1 A2 B2 A3 B3. This measures the added scene cost, not a before/after FPS gain from optimizations alone.

Each value below is the median of three runs’ per-phase p50 or p95. Times are milliseconds.

| Phase | A frame p50 / p95 | B frame p50 / p95 | Frame p50 delta | A GPU p50 | B GPU p50 | GPU delta | A / B game-thread p50 |
|---|---:|---:|---:|---:|---:|---:|---:|
| site | 3.755 / 4.460 | 3.846 / 4.481 | 0.091 | 3.308 | 3.448 | 0.140 | 1.099 / 1.283 |
| travel | 4.278 / 6.219 | 4.326 / 6.342 | 0.048 | 2.560 | 2.565 | 0.005 | 1.127 / 1.157 |
| far | 3.618 / 4.208 | 3.625 / 4.242 | 0.007 | 2.915 | 2.915 | 0.000 | 1.159 / 1.170 |

## Run stability

| Run | GPU before launch | Site frame p50 | Travel frame p50 | Far frame p50 | Terrain settle s |
|---|---|---:|---:|---:|---:|
| A1 | 0 %, 315 MHz, 2142 MiB | 3.771 | 4.269 | 3.622 | 3.07 |
| B1 | 0 %, 2895 MHz, 2089 MiB | 3.846 | 4.326 | 3.654 | 2.66 |
| A2 | 0 %, 2895 MHz, 2147 MiB | 3.755 | 4.278 | 3.618 | 2.88 |
| B2 | 0 %, 2895 MHz, 2090 MiB | 3.848 | 4.372 | 3.625 | 3.05 |
| A3 | 0 %, 2895 MHz, 2090 MiB | 3.747 | 4.302 | 3.585 | 2.54 |
| B3 | 0 %, 2895 MHz, 2090 MiB | 3.829 | 4.291 | 3.607 | 2.83 |

Median terrain settle: A 2.88 s; B 2.83 s.

The quick path measures the site idle, low flight while streaming, and the distant stopping point. The drill is paused in this scenario for repeatability. The separate working-site run covers active cutting, freight production and save/load. These are results on one high-end GPU, not lower-end or packaged-build guarantees. Frame time is recorded wall time; GPU time comes from RHI timestamps.
