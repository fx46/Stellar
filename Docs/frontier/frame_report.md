# Visual performance benchmark

1600 x 900, Development, identical cameras; three seconds warm-up and four seconds for frontier views; other views use four seconds warm-up and eight seconds sampling per view. Screenshot readback is outside measurement. GPU values are hardware timestamp durations reported by the RHI (n/a when unavailable).

| View | wall p50 / p95 / max ms | GPU p50 / p95 ms | frames |
|---|---|---|---|
| 01_daylight | 27.615 / 28.882 / 29.723 | 19.301 / 27.684 | 163 |
| 02_golden_hour | 26.023 / 29.511 / 30.023 | 20.077 / 28.313 | 157 |
| 03_service_deck | 24.691 / 26.903 / 27.807 | 17.386 / 26.113 | 165 |
| 04_planning | 20.732 / 22.687 / 23.419 | 11.774 / 19.406 | 202 |
| 05_cavern | 22.829 / 23.910 / 33.758 | 12.773 / 22.463 | 209 |
| 06_valley | 24.294 / 34.398 / 34.775 | 23.400 / 33.242 | 155 |
| 07_hauler | 23.592 / 33.523 / 34.693 | 13.459 / 29.751 | 164 |
