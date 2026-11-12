# Milestone 1 gate run

**ALL PASS**, in 38 s of real time.

Mine ore, hand it to the pit-head depot, haul it to the refinery's depot, smelt it, haul the ingots onward; remove the road (the refinery starves), rebuild it (production resumes); save mid-trip, run on, load. Iron counted on every frame.

- [x] the chain stands: pit-head depot, ore depot, refinery, ingot depot, far depot
- [x] two haulers: pit-head to ore depot, ingot depot to far depot
- [x] mined iron ore with the sculpt tool: 50 ore in 4 bites
- [x] handed 25 ore to the pit-head depot (E at the depot)
- [x] the ore hauler delivered to the ore depot (trips: 1)
- [x] the refinery smelted the hauled ore (1 ingots so far)
- [x] the ingot hauler moved output onward: 1 ingots at the far depot
- [x] removed the pit-head road
- [x] disconnected: the ore hauler reports "no route to Depot #3: no road connects it"
- [x] the ore stays at the pit-head (0 in the depot, 25 aboard the stuck hauler) and none reaches the ore depot
- [x] the refinery starves: starved - nothing it can use is arriving
- [x] no new ingots while disconnected (8 before, 8 after 32 s)
- [x] rebuilt the pit-head road (ok: 17 m, grade +0%)
- [x] reconnected: production resumed (9 ingots, was 8)
- [x] saved mid-trip 
- [x] loaded the save 
- [x] the world moved on between save and load (so the load is a real restore)
- [x] after loading, buffers, runs, hauler cargo, tasks and positions match the save exactly
- [x] the loaded chain keeps running (13 ingots on site, 12 at the far depot)
- [x] iron conserved on every frame (5690 frames, worst drift 0 units, 50 units in all)

## Notes

- Factory and haulers at 4x real time (-gatespeed=).
- Saved state:
```
node 3 in[1:14 ] out[] run -1 0.00
node 4 in[1:6 ] out[] run 2 2.70
node 5 in[] out[] run -1 0.00
node 6 in[] out[] run -1 0.00
node 7 in[2:8 ] out[] run -1 0.00
hauler 1 6->3 task 1 cargo[] at (-132379.60, -87503.59, 987420.62)
hauler 2 5->7 task 2 cargo[2:1 ] at (-132373.65, -87485.67, 987423.00)
```
