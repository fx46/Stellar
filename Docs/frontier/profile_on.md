> GPU was saturated outside the Unreal run. These single-run timings are retained for provenance and do not establish an isolated performance difference.

# Quick benchmark

Per phase: p50 / p95 ms. Compare builds with alternating runs on a quiet machine.

| phase | frames | frame | game | render | rhi | gpu |
|---|---|---|---|---|---|---|
| site | 336 | 24.26 / 26.07 | 2.02 / 2.39 | 24.24 / 26.06 | 2.15 / 2.56 | 13.66 / 23.37 |
| travel | 634 | 16.59 / 28.21 | 2.00 / 3.57 | 15.51 / 26.65 | 1.88 / 2.52 | 13.93 / 14.93 |
| far | 298 | 20.62 / 24.62 | 1.69 / 1.99 | 20.61 / 24.56 | 2.14 / 2.46 | 12.12 / 20.09 |

Terrain settled 3.04 s after the flight (streaming and remeshing).
