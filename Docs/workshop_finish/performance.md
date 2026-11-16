# Walking-distance fleet measurements

Old → new wheel updates, with identical original materials and the same binary. Medians of two per-run percentiles; wheel scope includes only samples with every nearby wheel animated. Frame/GPU times overlap CPU scopes and must not be added.

| Robots | Phase | Wheel CPU p50 ms | Presentation CPU p50 ms | Frame p50 / p95 ms | GPU p50 ms |
|---|---|---:|---:|---:|---:|
| 20 | moving | 0.059 → 0.033 | 0.801 → 0.747 | 4.67 / 5.91 → 4.59 / 5.73 | 4.073 → 4.086 |
| 20 | network_moving | 0.057 → 0.031 | 0.141 → 0.113 | 4.58 / 5.44 → 4.61 / 5.31 | 4.141 → 4.164 |
| 50 | moving | 0.145 → 0.077 | 1.998 → 1.853 | 4.81 / 6.46 → 4.65 / 5.93 | 4.148 → 4.153 |
| 50 | network_moving | 0.128 → 0.068 | 0.308 → 0.246 | 4.63 / 5.53 → 4.64 / 5.43 | 4.172 → 4.183 |

Final materials, one additional run at each population; current budget observation, not an isolated before/after art comparison.

| Robots | Phase | Frame p50 / p95 ms | GPU p50 ms |
|---|---|---:|---:|
| 20 | idle | 4.60 / 5.37 | 4.02 |
| 20 | moving | 4.78 / 6.02 | 4.16 |
| 20 | network_moving | 4.69 / 5.63 | 4.16 |
| 50 | idle | 4.64 / 5.43 | 4.09 |
| 50 | moving | 4.86 / 6.11 | 4.29 |
| 50 | network_moving | 4.79 / 5.74 | 4.26 |
