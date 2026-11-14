> GPU was saturated outside the Unreal run. These single-run timings are retained for provenance and do not establish an isolated performance difference.

# Quick benchmark

Per phase: p50 / p95 ms. Compare builds with alternating runs on a quiet machine.

| phase | frames | frame | game | render | rhi | gpu |
|---|---|---|---|---|---|---|
| site | 350 | 22.94 / 29.77 | 1.73 / 2.05 | 22.78 / 29.74 | 2.09 / 2.41 | 11.90 / 21.13 |
| travel | 897 | 13.32 / 22.74 | 1.52 / 3.28 | 13.47 / 22.42 | 1.73 / 2.36 | 7.95 / 18.41 |
| far | 307 | 19.25 / 25.74 | 1.61 / 1.93 | 19.31 / 25.64 | 2.09 / 2.40 | 12.92 / 20.09 |

Terrain settled 3.01 s after the flight (streaming and remeshing).
