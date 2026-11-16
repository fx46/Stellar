# Workshop and foundation checks — 2026-11-16

Both final Win64 Development targets build. Full automation: **57/57 passed**. The final awning-foot presentation adjustment was subsequently rebuilt and exercised by both workshop sizes and all body benchmarks. The gameplay and traffic code is the same as the full test run.

## final-art/workshop-1600: 40/40

`Saved/WorkshopSlice/final-art/workshop-1600/game.log`

- small opening still starts with one programmable robot
- detailed robot uses six components, including wheels/cargo/status
- starter deck has four modular spans and a branch socket
- a six-metre panel fits the branch socket
- panel construction pays its actual material cost
- duplicate panel placement is rejected
- a six-metre panel fits the branch socket
- panel construction pays its actual material cost
- duplicate panel placement is rejected
- a six-metre panel fits the branch socket
- panel construction pays its actual material cost
- duplicate panel placement is rejected
- shared panel endpoints automatically form a four-way junction
- constructing test panels does not create or consume freight
- modular workshop snapshot saves
- panel connections survive save and reload
- competing robot opens in the real cargo-program editor
- cargo program commits for the shared junction
- competing robot opens in the real cargo-program editor
- cargo program commits for the shared junction
- competing robot opens in the real cargo-program editor
- cargo program commits for the shared junction
- competing robot opens in the real cargo-program editor
- cargo program commits for the shared junction
- scratch junction starts with exactly 512 physical freight units
- every live robot completes three shared-junction deliveries
- every live robot completes three shared-junction deliveries
- every live robot completes three shared-junction deliveries
- every live robot completes three shared-junction deliveries
- competing live robot bodies never overlap
- live shared-junction freight is conserved every sampled frame
- competing live programs wait for traffic reservations
- an empty inner panel can be dismantled after parking
- a disconnected arm produces a visible no-route state
- the missing panel reconnects through ordinary foundation validation
- robot automatically resumes delivery after reconnection
- robot automatically resumes delivery after reconnection
- robot automatically resumes delivery after reconnection
- robot automatically resumes delivery after reconnection
- disconnect/reconnect conserves all 512 freight units

## final-art/workshop-960: 40/40

`Saved/WorkshopSlice/final-art/workshop-960/game.log`

- small opening still starts with one programmable robot
- detailed robot uses six components, including wheels/cargo/status
- starter deck has four modular spans and a branch socket
- a six-metre panel fits the branch socket
- panel construction pays its actual material cost
- duplicate panel placement is rejected
- a six-metre panel fits the branch socket
- panel construction pays its actual material cost
- duplicate panel placement is rejected
- a six-metre panel fits the branch socket
- panel construction pays its actual material cost
- duplicate panel placement is rejected
- shared panel endpoints automatically form a four-way junction
- constructing test panels does not create or consume freight
- modular workshop snapshot saves
- panel connections survive save and reload
- competing robot opens in the real cargo-program editor
- cargo program commits for the shared junction
- competing robot opens in the real cargo-program editor
- cargo program commits for the shared junction
- competing robot opens in the real cargo-program editor
- cargo program commits for the shared junction
- competing robot opens in the real cargo-program editor
- cargo program commits for the shared junction
- scratch junction starts with exactly 512 physical freight units
- every live robot completes three shared-junction deliveries
- every live robot completes three shared-junction deliveries
- every live robot completes three shared-junction deliveries
- every live robot completes three shared-junction deliveries
- competing live robot bodies never overlap
- live shared-junction freight is conserved every sampled frame
- competing live programs wait for traffic reservations
- an empty inner panel can be dismantled after parking
- a disconnected arm produces a visible no-route state
- the missing panel reconnects through ordinary foundation validation
- robot automatically resumes delivery after reconnection
- robot automatically resumes delivery after reconnection
- robot automatically resumes delivery after reconnection
- robot automatically resumes delivery after reconnection
- disconnect/reconnect conserves all 512 freight units

## verified/regression/yard-full: 27/27

`Saved/WorkshopSlice/verified/regression/yard-full/game.log`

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

## verified/regression/yard-compact: 27/27

`Saved/WorkshopSlice/verified/regression/yard-compact/game.log`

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

## verified/regression/frontier: 25/25

`Saved/WorkshopSlice/verified/regression/frontier/game.log`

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

## verified/regression/industrial: 22/22

`Saved/WorkshopSlice/verified/regression/industrial/game.log`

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
- iron conserved on every frame (7884 frames, worst drift 0 units, 46 units in all)
