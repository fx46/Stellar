# Contended diagnostic run

GPU utilization was 98% before Unreal launched. This is not an isolated budget comparison.

# Visual performance benchmark

1600 x 900, Development, identical cameras; three seconds warm-up and four seconds for frontier views; other views use four seconds warm-up and eight seconds sampling per view. Screenshot readback is outside measurement. GPU values are hardware timestamp durations reported by the RHI (n/a when unavailable).

| View | wall p50 / p95 / max ms | GPU p50 / p95 ms | frames |
|---|---|---|---|
| 01_daylight | 15.300 / 21.715 / 29.669 | 6.574 / 11.045 | 261 |
| 08_rock_contact | 14.253 / 20.542 / 26.290 | 3.755 / 9.392 | 283 |
