# Visual performance benchmark

1600 x 900, Development, identical cameras; four seconds warm-up followed by eight seconds sampling per view. Screenshot readback is outside measurement. GPU values are hardware timestamp durations reported by the RHI (n/a when unavailable).

| View | wall p50 / p95 / max ms | GPU p50 / p95 ms | frames |
|---|---|---|---|
| 01_eye | 3.548 / 4.892 / 12.736 | 2.752 / 3.319 | 2184 |
| 02_rock_field | 3.521 / 4.955 / 12.994 | 2.592 / 3.137 | 2189 |
| 03_planning | 3.283 / 4.842 / 17.915 | 2.074 / 2.648 | 2238 |
| 04_cavern | 3.445 / 5.106 / 17.698 | 2.252 / 2.804 | 2143 |
| 05_water | 3.487 / 5.339 / 17.632 | 2.255 / 2.793 | 2115 |
| 06_orbit | 3.230 / 4.613 / 16.498 | 2.354 / 2.970 | 2303 |
