# Milestone 1: make a surface factory depend on physical deliveries

Gate (from [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md)): manually mine ore, build a route, assemble a
hauler, deliver to a refinery and move its output onward. A disconnected route visibly starves the
machine; reconnecting it restores production. Counts remain conserved across transfers and save/load.

## Progress

| Backlog item | State |
|---|---|
| 8. Factory/machine/port identities and local buffers; one refinery cannot consume an unconnected storage inventory | **Done** (2026-11-10) |
| 9. Paid surface foundations, placement preview, a straight road/ramp kit | Next |
| 10. Generalized destinations; one wheeled hauler between two surface depots | |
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

## Verification

`Automation RunTests Stellar` (20 tests, all passing on 2026-11-10), including:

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
