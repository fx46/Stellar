# Milestone 1: make a surface factory depend on physical deliveries

Gate (from [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md)): manually mine ore, build a route, assemble a
hauler, deliver to a refinery and move its output onward. A disconnected route visibly starves the
machine; reconnecting it restores production. Counts remain conserved across transfers and save/load.

## Progress

| Backlog item | State |
|---|---|
| 8. Factory/machine/port identities and local buffers; one refinery cannot consume an unconnected storage inventory | **Done** (2026-11-10) |
| 9. Paid surface foundations, placement preview, a straight road/ramp kit | **Done** (2026-11-12) |
| 10. Generalized destinations; one wheeled hauler between two surface depots | **Done** (2026-11-12) |
| 11. Local input/output transfers wired into real machine production | **Done** (2026-11-12): docked links, hand delivery and haulers feed real production; a second hauler moves the refinery's ingots onward |
| 12. Save/reload the complete route, inventories and working hauler; a blocked road | **Done** (2026-11-12): roads, buffers, runs, depot stock and haulers mid-trip save and reload exactly; a removed road blocks the hauler and starves the machine, in the game (`-gate`) |
| **Gate** | **Passed** (2026-11-12): [gate report](milestone_1/gate_report.md) |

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

## Item 10: what exists

`Game/Hauler` (engine-free, like the factory; `Game/HaulerVisuals.cpp` places and draws haulers on
`AStructuresActor`). The Godot drone's cargo program reduced to its surface core: a fixed loop.

- **Assignment.** Build mode, key 6: LMB the depot or machine to load at, then where to unload; the
  hauler costs 11 Iron Ingot (the Godot cargo hauler's core, two cargo pods and two wheel sets) + 10
  Stone. RMB / X on a hauler dismantles it: half its cost and all its cargo come back, refused if that
  would not fit in the pockets. God mode and the authored test site place it free.
- **Destinations are structures.** A hauler stops just outside the footprint edge nearest the road
  it arrives by and moves items with the factory's own `Collect` / `Deliver`, so counts are conserved
  exactly as for hand delivery: it loads a depot's stock or a machine's output, unloads into a depot's
  stock or a machine's input. It carries whatever the source holds that the target accepts (a
  refinery takes only recipe inputs, so stone stays behind). Capacity 40; 10 items/s load and unload;
  it leaves with a partial load when the source runs dry, and waits ("waiting: nothing at ...") when
  there is nothing at all.
- **Routes over the roads.** Road ends within 1 m are one junction; a road is an edge both ways
  unless one-way. A stop or the hauler joins the network by standing on a road or by a straight
  off-road leg of at most 16 m to a road end (two stops within 16 m need no road). Shortest path by
  length (Dijkstra over the junctions). `FRoadSet` now has a revision that changes on every add,
  remove and load; a hauler replans whenever it changes.
- **Driving.** Kinematic along the path at 6 m/s, slower climbing (up to 45 % at the 12 % limit when
  fully loaded), a little slower down steep ramps. Drawn on the road slab's surface where it is on a
  road, else on the ground under it, pitched with the ramp.
- **The broken route.** Remove a road and the hauler stops with "no route to Depot #3: no road
  connects it" (its roof light turns red, amber while waiting for cargo, green working). The refinery
  downstream runs dry. Rebuild the road and it replans and resumes.
- **Site stock.** The planning view's view-only stock now includes what haulers carry, and lists each
  hauler's loop, task, cargo and why it is blocked.
- **Saves.** An optional `HAUL` section holds each hauler's loop, task, position, heading, cargo and
  partial transfer; routes are replanned after loading. Older saves without the section load with no
  haulers.
- **Test site.** A pit-head depot at the ramp's top and a 17 m road across the yard to the ore depot
  that feeds the refinery, with a hauler on the loop. Mined ore dropped at the pit-head depot (E) now
  reaches the refinery by road and its ingots the ingot depot by the docked chain.

Not done here (see items 11-12 below): reassignment, stop queueing. Still not done: road-following
beyond the centre line (no lanes, no passing); the "13_hauler" tour shot seeds the pit-head depot
rather than mining (the gate run mines).

![The yard hauler, loaded, on its way from the pit-head depot to the ore depot (tour shot 13)](milestone_1/13_hauler.png)

## Items 11-12 and the gate: what exists

- **Reassignment.** In hauler mode (build mode, 6), LMB on an existing hauler, then where it should
  load, then where to unload: a new loop, free. It keeps its cargo: with cargo it drives on to unload
  at the new target (whatever that target refuses stays aboard), empty it goes to load at the new
  source (`FHaulerSet::Reassign`, `AStructuresActor::ReassignHauler`).
- **One hauler at a stop at a time.** A hauler driving to a stop counts who is ahead of it there:
  whoever is loading or unloading at it, and whoever drives to it with less of the way left (ties by
  ID). With N ahead it stops N x 8 m short along its path and says "queued at Depot #3 (1 ahead)" (amber
  roof light); its turn comes when the one at the stop leaves. No reservations are saved: the queue is
  rebuilt from positions every step.
- **Removed under a loop.** Dismantling a hauler's source or target (allowed once it is empty) leaves
  the hauler standing where it is with its cargo, saying "its target is gone" / "its source is gone"
  (red roof light); a new loop sends it on. Nothing is lost.
- **Output onward.** The test site has a second hauler taking the refinery's ingots from the ingot
  depot along a road across the yard to a far depot, so the chain runs end to end: pit-head depot ->
  hauler -> ore depot -> refinery -> ingot depot -> hauler -> far depot.
- **The gate, played in the game.** `-gate=<dir>` (`Game/StellarGate.cpp`) runs the gate with the real
  pawn, terrain and structures and writes `report.md` and screenshots, in about 40 s of real time:
  1. Stands on the ramp facing deposit A, aims at it and bites with the sculpt tool until the pockets
     hold iron ore (about 50 ore in four bites).
  2. Walks to the pit-head depot and hands in half (the E delivery, `DirectDeliver`).
  3. Waits for the ore hauler, the refinery and the ingot hauler: ingots reach the far depot.
  4. Once the first batch is smelted, removes the pit-head road and hands in the rest. The ore hauler
     reports "no route", the ore stays at the pit-head (aboard the stuck hauler), the refinery
     reports "starved" and makes no ingot for 32 s of simulated time.
  5. Rebuilds the road: the hauler replans and production resumes.
  6. Saves mid-trip, lets the world run on 3 s, loads: every buffer, run, hauler cargo, task and
     position matches the save exactly, and the chain keeps running.
  Iron (ore and crushed iron 1, ingots 3, a run's consumed inputs, the pockets and haulers' cargo)
  is counted on every frame from the end of mining and never changes. The factory and haulers run at
  4x real time during the run (`AStructuresActor::SetSimulationSpeed`, test-only; `-gatespeed=`); every
  rule is the one used in play.

![Gate run: the chain running, the ore hauler on the pit-head road and the ingot hauler at the far depot's road](milestone_1/14_gate_chain_running.png)

![Gate run, disconnected: the pit-head road removed, the ore hauler stuck at the pit-head (red light), the refinery starved (amber)](milestone_1/15_gate_disconnected.png)

Left for milestone 2: lanes and passing (vehicles follow the centre line, and two haulers meeting
head-on pass through each other), junction rules and signals, waiting bays (queues stop on the road
itself), dispatch beyond fixed loops, road-following for heavy haulers versus couriers.

## Verification

`Automation RunTests Stellar` (32 tests, all passing on 2026-11-12), including:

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

Item 10 adds `Stellar.Haulers.Routing` (connected roads route end to end, from a road's middle, short
hops without a road, a removed segment leaves no route and says why, rebuilt it routes again, one-way
roads), `Stellar.Haulers.Loop` (100 ore delivered in three trips with iron conserved on every tick;
removing the road stops deliveries and reports "no route", rebuilding it delivers the rest; a refinery
target never receives stone) and `Stellar.Haulers.Save` (a hauler mid-trip round-trips and the reloaded
one finishes the job identically, truncated data is refused, haulers through the world save, and a save
with its `HAUL` section stripped still loading).

Items 11-12 add `Stellar.Haulers.Reassign` (a loaded hauler sent to a new target delivers its cargo
there, ore conserved on every tick; empty, it goes to the new source), `Stellar.Haulers.Queue` (two
haulers on one loop never load or unload at one stop together; the second queues at least 8 m back,
saying so; both deliver everything) and `Stellar.Haulers.RemovedStop` (target dismantled under a
loaded hauler: it stops, keeps its cargo and says why; a new loop delivers it; source removed likewise).
The gate run (`-gate=<dir>`) passed every check: [gate report](milestone_1/gate_report.md).
