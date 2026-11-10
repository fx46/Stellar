# Visual performance benchmark

1600 x 900, Development, identical cameras; four seconds warm-up followed by eight seconds sampling per view. Screenshot readback is outside measurement. GPU values are hardware timestamp durations reported by the RHI (n/a when unavailable).

| View | wall p50 / p95 / max ms | GPU p50 / p95 ms | frames |
|---|---|---|---|
| 01_eye | 4.177 / 5.191 / 6.909 | 3.097 / 3.289 | 1894 |
| 02_rock_field | 4.118 / 4.972 / 7.152 | 2.944 / 3.106 | 1929 |
| 03_planning | 3.846 / 4.814 / 6.821 | 2.321 / 2.946 | 2068 |
| 04_cavern | 3.551 / 4.522 / 5.628 | 2.381 / 2.616 | 2213 |
| 05_water | 3.950 / 5.082 / 17.517 | 2.491 / 2.935 | 1985 |
| 06_orbit | 3.498 / 4.441 / 6.363 | 2.545 / 2.773 | 2261 |
