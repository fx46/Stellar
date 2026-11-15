# Milestone 1 gate run

**ALL PASS**, in 44 s of real time.

Mine ore, hand it to the pit-head depot, haul it to the refinery's depot, smelt it, haul the ingots onward; remove the road (the refinery starves), rebuild it (production resumes); save mid-trip, run on, load. Iron counted on every frame.

- [x] the chain stands: pit-head depot, ore depot, refinery, ingot depot, far depot
- [x] two haulers: pit-head to ore depot, ingot depot to far depot
- [x] mined iron ore with the sculpt tool: 46 ore in 3 bites
- [x] handed 23 ore to the pit-head depot (E at the depot)
- [x] the ore hauler delivered to the ore depot (trips: 1)
- [x] the refinery smelted the hauled ore (4 ingots so far)
- [x] the ingot hauler moved output onward: 1 ingots at the far depot
- [x] send hauler clear before road removal:
- [x] restore ore hauling assignment:
- [x] removed the pit-head road
- [x] disconnected: the ore hauler reports "no route to Depot #6: no road connects it"
- [x] the ore stays at the pit-head (23 in the depot, 0 aboard the stuck hauler) and none reaches the ore depot
- [x] the refinery starves: starved - nothing it can use is arriving
- [x] no new ingots while disconnected (7 before, 7 after 32 s)
- [x] rebuilt the pit-head road (ok: 14 m, grade +0%)
- [x] reconnected: production resumed (8 ingots, was 7)
- [x] saved mid-trip
- [x] loaded the save
- [x] the world moved on between save and load (so the load is a real restore)
- [x] after loading, buffers, runs, hauler cargo, tasks and positions match the save exactly
- [x] the loaded chain keeps running (12 ingots on site, 8 at the far depot)
- [x] iron conserved on every frame (7928 frames, worst drift 0 units, 46 units in all)

## Notes

- Factory and haulers at 4x real time (-gatespeed=).
- Saved state:
```
node 3 in[1:13 ] out[] run -1 0.00
node 4 in[1:6 ] out[] run 2 1.30
node 5 in[] out[] run -1 0.00
node 6 in[] out[] run -1 0.00
node 7 in[2:7 ] out[] run -1 0.00
node 8 in[] out[] run -1 0.00
node 9 in[] out[] run -1 0.00
hauler 1 6->3 task 0 cargo[] at (122659.02, -11730.18, 992327.58)
hauler 2 5->7 task 2 cargo[2:1 ] at (122662.62, -11711.95, 992327.36)
hauler 3 8->3 task 1 cargo[] at (122561.98, -11767.75, 992325.03)
hauler 4 9->7 task 1 cargo[] at (122544.44, -11779.79, 992327.05)
```
