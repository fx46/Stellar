# Milestone 1: make a surface factory depend on physical deliveries

Gate (from [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md)): manually mine ore, build a route, assemble a
hauler, deliver to a refinery and move its output onward. A disconnected route visibly starves the
machine; reconnecting it restores production. Counts remain conserved across transfers and save/load.

## Progress

| Backlog item | State |
|---|---|
| 8. Factory/machine/port identities and local buffers; one refinery cannot consume an unconnected storage inventory | **Done** (2026-11-10) |
| 9. Paid surface foundations, placement preview, a straight road/ramp kit | **Done** (2026-11-12) |
| 10. Generalized destinations; one wheeled hauler between two surface depots | Next |
| 11. Local input/output transfers wired into real machine production | Partly: docked links and hand delivery feed real production; haulers are the missing carrier |
| 12. Save/reload the complete route, inventories and working hauler; a blocked road | Partly: buffers, runs and depot stock save and reload |

## Item 8: what exists

`Game/Factory` (engine-free, port of the Godot `ShipSim` crafters without the ship):

- **Identity.** A factory node's ID is its structure's ID; a port is (structure ID, port index). Both
  are stable across saves. Ports are declared per structure type with a local position and facing:
  a depot has one storage port at its loading door; a refinery has an input port at its back hopper
  and an output port at its front chute.
- **Local buffers.** A machine has an input and an output buffer (24 items each) and only ever
  touches them. A depot holds 400 items. There is no shared pool.
- **Explicit transfers.** Items move only (a) along a link between two docked ports, at 4 items/s
  per port, or (b) carried to the structure: `Deliver` / `Collect`, used by the astronaut's E /
  Shift+E now and by haulers later. A machine input takes only what one of its recipes uses.
- **Links from geometry.** Ports dock when they face each other within 0.75 m across and 1.2 m in
  height (1 m snapping lines them up). Links are rebuilt whenever a structure is placed, removed or
  loaded, so they are never saved and cannot disagree with the world.
- **Status.** Working, starved (supply linked but empty), disconnected (nothing linked to its input),
  blocked (output full). A refinery's roof light shows it: green working, amber starved or blocked,
  red with no supply connected. Inspect lines (planning view, build mode, or walking up to it) give
  status, run progress, buffers and what feeds what.
- **Planning visibility without remote consumption.** The planning view lists the site's total
  stock, marked view only; nothing consumes from it.
- **Saves.** An optional `FCTY` section holds node buffers, the current run (by recipe ID) and its
  progress. Loading validates bounds and capacities and checks every node against a structure of the
  same type; older saves without the section load with empty buffers.
- **Removal.** A depot or machine that holds items (including a run's consumed inputs) cannot be
  removed until it is emptied, so nothing is destroyed.
- **Recipes.** The Godot refinery set: crushed iron/copper, iron ore, copper ore (3 to 1 ingot), quartz
  (2 to 1 silicon). Crushers and assemblers come with their machines. There is no power net yet.

The test site now has the first chain, docked port to port: the ore depot feeds a refinery, whose
chute fills an ingot depot. Ore still has to be mined and carried to the first depot. The site tour's
`11_refinery_chain` shot seeds that depot and records the chain working.

## Item 9: what exists

`Game/Construction` and `Game/Roads` (engine-free), built through `AStructuresActor` and the build tool:

- **Paid construction.** Placing takes the bill from the astronaut's pockets; nothing is taken when the
  placement fails. Concrete work costs Stone (what every bite of regolith yields), steel parts Iron
  Ingots (what the test site's refinery chain makes from mined ore):

  | What | Cost |
  |---|---|
  | Foundation pad | 24 Stone |
  | Depot | 30 Stone + 4 Iron Ingot |
  | Survey beacon | 6 Stone |
  | Refinery | 20 Stone + 14 Iron Ingot (the Godot refinery module's 14 ingots) |
  | Road | 1.5 Stone per metre of a 6 m road (a 24 m road: 36 Stone) |

  The preview line shows the price, or what is short ("needs 30 Stone (have 12) + 4 Iron Ingot (have
  0)") and blocks the placement. **Dismantling returns half of every material, rounded down** (the Godot
  BuildController's rule); it is refused when the refund would not fit in the pockets, so nothing is
  lost. God mode builds and dismantles free. Authored test-site structures are placed free; dismantling
  them still refunds half (an accepted shortcut for now). The planning view pays from the pockets too,
  wherever the astronaut stands: a stand-in until haulers or build drones carry materials.
- **Road kit (key 5 in build mode).** Click the start, then the end; the next segment chains on from the
  last end, RMB cancels. With snapping on (B), the start snaps to an existing road end within 4 m or the
  middle of the nearest pad edge within 6 m; the heading snaps to 15 degree steps in the nearest pad's
  frame (or the site's), the length to 2 m, and an end within 4 m of another road's end joins it exactly.
  A segment is 4 to 64 m long and 6 m wide. **The steepest ramp is 12 %**; steeper is refused ("too
  steep: 15% (at most 12%) - make the ramp longer"), as is a bed needing more than 6 m of cut or fill,
  or one crossing a structure (a road may start at a pad's edge). The translucent slab preview is
  green or red with the reason and the price.
- **The bed.** A placed road queues a tilted Flatten along the segment (2 m blended shoulders past its
  edges and ends) and the terrain takes it when free, with no mining payout; saves wait for queued
  gradings. The road draws as a dark slab 5 cm above the bed with pale edge lines and a dashed centre
  line, in the structures' instance batches. Removing a road keeps the graded bed (it is terrain).
- **Road data for what comes next.** `FRoad`: stable ID, body ID, start and end on the surface's centre
  line in the planet frame, width, lane count (2) and one-way flag; grade, run and frame are derived.
  Nothing routes over them yet: lanes, junctions and direction are milestone 2's.
- **Saves.** An optional `ROAD` section; saves from before it load with no roads.

Not done: structures do not yet check for roads under their footprint; adjacent segments with different
grades overlap 2 m at the joint, where the later grading wins (a step of at most 0.5 m); the HUD's build
panel still names the last structure type in road mode (the preview line carries the road's state).

![A road across the yard and an 8 % ramp off its edge (tour shot 12)](milestone_1/12_road_and_ramp.png)

## Verification

`Automation RunTests Stellar` (25 tests, all passing on 2026-11-12), including:

- `Stellar.Factory.UnconnectedStorageIsNotConsumed`: a refinery beside an unlinked depot of ore makes
  nothing in 30 s, the depot keeps every item, the refinery reports no supply, and the site stock still
  shows the ore.
- `Stellar.Factory.DockedChainProduces`: 30 ore become exactly 10 ingots in the far depot; iron (ore +
  3 x ingots + a run's consumed ore) is conserved on every one of 600 ticks.
- `Stellar.Factory.DisconnectStarvesReconnectRestores`: moving the supply depot away stops output and
  leaves its ore untouched; docking it again restores production.
- `Stellar.Factory.HandDeliveryAndPorts`: stone is refused by a refinery, ore is accepted, ingots are
  collected, ore cannot be taken out of an output port, depot capacity loses nothing.
- `Stellar.Factory.SaveRoundTrip`: buffers, the run in progress and its progress survive; links are
  rebuilt; the reloaded factory produces the same; mismatched or damaged data is refused.

![The test site chain running: ore depot, refinery (green roof light: working), ingot depot](milestone_1/11_refinery_chain.png)

Item 9 adds `Stellar.Construction.Payment` (prices, all-or-nothing payment and refund, refusal when
short or when a refund does not fit, Stone conserved over a build/dismantle sequence),
`Stellar.Roads.Rules` (run, grade, the 12 % limit, length limits, relief, a depot in the way, a road
leaving a pad's edge, the graded bed within 0.15 m of the ramp's line) and `Stellar.Roads.SetAndSave`
(lookup, nearest end, round trip, damaged data refused, roads through the world save, and a save with
its `ROAD` section stripped still loading).
