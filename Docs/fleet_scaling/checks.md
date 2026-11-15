# Fleet/traffic verification — 2026-11-15

Editor and Game Win64 Development builds succeeded. Full automation: **55/55 passed**. Both compact lane-capacity/reserve-through fixtures and the three-robot deadlock/recovery fixture pass. The genuine v1 saved queue and large-fleet freight conservation tests pass.

The following lines are extracted from completed live runs. These are functional checks, not clean GPU timing. Each run uses scratch saves. Source paths are relative to the Unreal project.

## yard-full: 27/27

`Saved/FleetScaling/verified-regressions/yard-full/game.log`

- fresh starter yard contains no giant drill
- one starter robot exists
- finite starter stock is stored physically, not a global pool
- starter pockets contain construction materials
- starter robot waits for a player program
- robot instruction draft opens
- cancel discards edits without changing execution
- player program applies through the real editor
- one-delivery program returns and parks safely at its source
- program delivers exactly seven selected items
- program leaves unselected stone untouched
- all 192 authored freight units remain accounted for
- dismantling the supporting foundation hides workshop props
- restoring the foundation restores the workshop presentation
- asynchronous yard save starts during a draft
- saving cancels the transient program draft
- yard save finishes successfully
- yard save reloads
- reload restores committed program and pause state
- save and reload conserve yard freight
- legacy quarry scenario snapshot writes
- yard save restores its scene after visiting the quarry
- scenario switching creates no duplicate starter robot
- quarry save restores a newly created rig and its scene
- restoring a rig authors no extra terrain, bins or roads
- returning to the yard restores exact freight again
- view changes do not regrant starter materials

## yard-compact: 27/27

`Saved/FleetScaling/verified-regressions/yard-compact/game.log`

- fresh starter yard contains no giant drill
- one starter robot exists
- finite starter stock is stored physically, not a global pool
- starter pockets contain construction materials
- starter robot waits for a player program
- robot instruction draft opens
- cancel discards edits without changing execution
- player program applies through the real editor
- one-delivery program returns and parks safely at its source
- program delivers exactly seven selected items
- program leaves unselected stone untouched
- all 192 authored freight units remain accounted for
- dismantling the supporting foundation hides workshop props
- restoring the foundation restores the workshop presentation
- asynchronous yard save starts during a draft
- saving cancels the transient program draft
- yard save finishes successfully
- yard save reloads
- reload restores committed program and pause state
- save and reload conserve yard freight
- legacy quarry scenario snapshot writes
- yard save restores its scene after visiting the quarry
- scenario switching creates no duplicate starter robot
- quarry save restores a newly created rig and its scene
- restoring a rig authors no extra terrain, bins or roads
- returning to the yard restores exact freight again
- view changes do not regrant starter materials

## frontier: 25/25

`Saved/FleetScaling/verified-regressions/frontier/game.log`

- walking-height camera remains in the excavated forecourt
- detailed frontier stays below 60 instanced batches
- detailed haulers stay within 12 components each
- physical loading bins exist
- frontier hauler can reach its source over the graded roads
- spoil hauler has a separate loading bay and a surface route
- drill advances through committed live terrain edits
- excavation produces real removed-volume freight
- the planned tunnel changes the planet density
- mined freight travels by hauler and is refined into ingots
- all drill freight accounted for through processing (436 / 436 raw units)
- save committed terrain and frontier state:
- restore the frontier save:
- cut progress and every buffered freight item restore exactly
- quarry dressing stays within 9 batches / 600 ground fragments
- edited quarry ground has visible, grounded dressing
- digging beneath quarry fragments hides unsupported dressing
- restoring terrain restores the derived dressing exactly
- empty spoil storage has no visible stockpile
- stockpile presentation follows real bin inventory
- moving a structure over rubble refreshes dressing without changing structure count
- moving the structure away restores the covered dressing
- same-count structure replacement refreshes covered rubble
- restoring the original layout restores dressing after replacement
- spoil inspection camera is in open air

## industrial: 22/22

`Saved/FleetScaling/verified-regressions/industrial/game.log`

- the chain stands: pit-head depot, ore depot, refinery, ingot depot, far depot
- two haulers: pit-head to ore depot, ingot depot to far depot
- mined iron ore with the sculpt tool: 46 ore in 3 bites
- handed 23 ore to the pit-head depot (E at the depot)
- the ore hauler delivered to the ore depot (trips: 1)
- the refinery smelted the hauled ore (4 ingots so far)
- the ingot hauler moved output onward: 1 ingots at the far depot
- send hauler clear before road removal:
- restore ore hauling assignment:
- removed the pit-head road
- disconnected: the ore hauler reports "no route to Depot #6: no road connects it"
- the ore stays at the pit-head (23 in the depot, 0 aboard the stuck hauler) and none reaches the ore depot
- the refinery starves: starved - nothing it can use is arriving
- no new ingots while disconnected (7 before, 7 after 32 s)
- rebuilt the pit-head road (ok: 14 m, grade +0%)
- reconnected: production resumed (8 ingots, was 7)
- saved mid-trip
- loaded the save
- the world moved on between save and load (so the load is a real restore)
- after loading, buffers, runs, hauler cargo, tasks and positions match the save exactly
- the loaded chain keeps running (12 ingots on site, 8 at the far depot)
- iron conserved on every frame (1612 frames, worst drift 0 units, 46 units in all)

## 100 robots, cache off: 10/10

`Saved/FleetScaling/final-off/presentation-100-cpu/game.log`

- requested presentation fleet exists
- 100 robots use 1100 components
- first robot has a visible ground pose
- stationary robot re-grounds after terrain is removed
- restoring terrain restores the stationary robot pose
- a foundation can be placed under the stationary test robot
- occupied foundation refuses removal with the compact footprint
- network changes invalidate the stationary ground pose
- scene restore rebuilds an identical pose despite repeated robot IDs
- render benchmark does not consume or spawn robots

## 500 robots, cache off: 10/10

`Saved/FleetScaling/final-off/presentation-500-cpu/game.log`

- requested presentation fleet exists
- 500 robots use 5500 components
- first robot has a visible ground pose
- stationary robot re-grounds after terrain is removed
- restoring terrain restores the stationary robot pose
- a foundation can be placed under the stationary test robot
- occupied foundation refuses removal with the compact footprint
- network changes invalidate the stationary ground pose
- scene restore rebuilds an identical pose despite repeated robot IDs
- render benchmark does not consume or spawn robots

## 100 robots, cache on: 10/10

`Saved/FleetScaling/final-on/presentation-100-cpu/game.log`

- requested presentation fleet exists
- 100 robots use 1100 components
- first robot has a visible ground pose
- stationary robot re-grounds after terrain is removed
- restoring terrain restores the stationary robot pose
- a foundation can be placed under the stationary test robot
- occupied foundation refuses removal with the compact footprint
- network changes invalidate the stationary ground pose
- scene restore rebuilds an identical pose despite repeated robot IDs
- render benchmark does not consume or spawn robots

## 500 robots, cache on: 10/10

`Saved/FleetScaling/final-on/presentation-500-cpu/game.log`

- requested presentation fleet exists
- 500 robots use 5500 components
- first robot has a visible ground pose
- stationary robot re-grounds after terrain is removed
- restoring terrain restores the stationary robot pose
- a foundation can be placed under the stationary test robot
- occupied foundation refuses removal with the compact footprint
- network changes invalidate the stationary ground pose
- scene restore rebuilds an identical pose despite repeated robot IDs
- render benchmark does not consume or spawn robots
