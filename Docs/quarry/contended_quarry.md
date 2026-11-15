# Contended diagnostic run

GPU utilization was 98% before Unreal launched. This is not an isolated budget comparison.

# Visual performance benchmark

1600 x 900, Development, identical cameras; three seconds warm-up and four seconds for frontier views; other views use four seconds warm-up and eight seconds sampling per view. Screenshot readback is outside measurement. GPU values are hardware timestamp durations reported by the RHI (n/a when unavailable).

| View | wall p50 / p95 / max ms | GPU p50 / p95 ms | frames |
|---|---|---|---|
| 01_daylight | 15.142 / 22.800 / 28.422 | 7.142 / 12.177 | 267 |
| 08_rock_contact | 14.810 / 21.305 / 30.054 | 3.779 / 10.112 | 272 |
