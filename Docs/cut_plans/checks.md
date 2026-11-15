# Cut-plan verification — 2026-11-15

Editor/Game Development builds and 49/49 automated tests pass. Live run output: `Saved/CutPlans/final`.

## survey-full: 21 checks passed

- player can open a cut survey on the installed rig
- wheel changes the draft endpoint
- draft does not change the committed plan
- preview makes no terrain edits
- cancel preserves the committed plan
- player confirms the draft
- confirmed plan stays paused until explicitly run
- confirm does not reauthor terrain, roads, bins or deposits
- pending terrain transaction defers confirmation and keeps the draft open
- live drill stops exactly at the chosen two metre endpoint
- chosen cut produces actual removed-volume freight
- chosen cut removes real rock
- completed short plan can be extended
- save during survey succeeds
- save cancels the transient draft and preserves the committed endpoint
- extension changes target without resetting progress
- short plan save reloads
- load restores exact progress and short endpoint
- draft, extension and reload preserve excavated volume and stored freight
- live actor rejects a plan behind completed work
- rejected plan preserves committed progress

## survey-compact: 21 checks passed

- player can open a cut survey on the installed rig
- wheel changes the draft endpoint
- draft does not change the committed plan
- preview makes no terrain edits
- cancel preserves the committed plan
- player confirms the draft
- confirmed plan stays paused until explicitly run
- confirm does not reauthor terrain, roads, bins or deposits
- pending terrain transaction defers confirmation and keeps the draft open
- live drill stops exactly at the chosen two metre endpoint
- chosen cut produces actual removed-volume freight
- chosen cut removes real rock
- completed short plan can be extended
- save during survey succeeds
- save cancels the transient draft and preserves the committed endpoint
- extension changes target without resetting progress
- short plan save reloads
- load restores exact progress and short endpoint
- draft, extension and reload preserve excavated volume and stored freight
- live actor rejects a plan behind completed work
- rejected plan preserves committed progress

## frontier: 25 checks passed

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

## industrial-gate: 22 checks passed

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
- iron conserved on every frame (7447 frames, worst drift 0 units, 46 units in all)
