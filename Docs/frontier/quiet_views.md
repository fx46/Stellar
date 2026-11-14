# Clean working-site frame check — 2026-11-14

RTX 5080 / Ryzen 7 9800X3D, Unreal 5.8.4 Development, hardware ray-traced Lumen. GPU idle before launch. Same code as the three-pair comparison; the live gate also verifies committed cuts, physical freight, smelting and exact restoration.

# Visual performance benchmark

1600 x 900, Development, identical cameras; three seconds warm-up and four seconds for frontier views; other views use four seconds warm-up and eight seconds sampling per view. Screenshot readback is outside measurement. GPU values are hardware timestamp durations reported by the RHI (n/a when unavailable).

| View | wall p50 / p95 / max ms | GPU p50 / p95 ms | frames |
|---|---|---|---|
| 01_daylight | 3.978 / 4.377 / 6.236 | 3.609 / 3.744 | 1005 |
| 02_golden_hour | 4.093 / 4.733 / 6.560 | 3.728 / 3.820 | 973 |
| 03_service_deck | 4.049 / 4.521 / 5.848 | 3.709 / 3.833 | 985 |
| 04_planning | 3.553 / 4.190 / 4.852 | 2.837 / 2.924 | 1112 |
| 05_cavern | 3.702 / 4.506 / 5.730 | 3.040 / 3.136 | 1065 |
| 06_valley | 4.148 / 4.651 / 5.399 | 3.789 / 3.867 | 964 |
| 07_hauler | 3.940 / 4.531 / 6.106 | 3.570 / 3.718 | 1006 |
