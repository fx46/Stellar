# Working-site diagnostic frame samples

Captured during a session affected by external GPU contention. These samples are retained with the rendered views; they do not establish an isolated performance budget.

# Visual performance benchmark

1600 x 900, Development, identical cameras; three seconds warm-up and four seconds for frontier views; other views use four seconds warm-up and eight seconds sampling per view. Screenshot readback is outside measurement. GPU values are hardware timestamp durations reported by the RHI (n/a when unavailable).

| View | wall p50 / p95 / max ms | GPU p50 / p95 ms | frames |
|---|---|---|---|
| 01_daylight | 27.420 / 32.660 / 35.171 | 19.420 / 30.807 | 155 |
| 02_golden_hour | 26.258 / 33.695 / 36.401 | 24.115 / 26.214 | 149 |
| 03_service_deck | 24.313 / 31.212 / 32.260 | 22.656 / 24.380 | 156 |
| 04_planning | 22.833 / 24.615 / 30.445 | 10.410 / 17.122 | 197 |
| 05_cavern | 13.835 / 21.735 / 30.886 | 3.554 / 10.743 | 299 |
| 06_valley | 25.732 / 33.008 / 35.308 | 23.964 / 25.788 | 151 |
| 07_hauler | 25.354 / 28.831 / 34.412 | 17.355 / 26.909 | 162 |
| 08_rock_contact | 24.012 / 27.440 / 28.846 | 11.175 / 19.282 | 182 |
| 09_spoil_storage | 23.673 / 24.991 / 31.219 | 10.852 / 22.684 | 176 |
