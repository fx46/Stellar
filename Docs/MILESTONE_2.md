# Milestone 2: prove that designing roads is fun

Gate (from [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md)): a crossing and depot bottleneck produce
understandable queues. A player can improve throughput by changing lanes, signals or waiting space.
Too-steep/narrow routes are rejected with explanations before dispatch, not discovered through stuck
bots.

Milestone 1 left: vehicles follow the centre line only, head-on haulers pass through each other, no
junction rules, queues stop on the road itself, fixed loops only.

## Progress

| Plan item | State |
|---|---|
| Road drawing, snapping, curve/ramp previews, cost/validity feedback | Straight segments and ramps with snapping, preview, cost and reasons exist from milestone 1; curves to do |
| Directed lanes, lane classes, depot entrances, waiting bays, junction connectors; validate width, clearance, grade, turn radius | **Lanes and connectors done** (2026-11-13, slice 1); a stop's bay is reserved like a junction. Lane classes, entrances, waiting bays and route validation to do |
| Occupancy/reservations, braking, junction conflict zones, entry signals, reserve-through | **Done except signals** (2026-11-13, slice 1) |
| Planned route vs occupancy vs reservations; road edits invalidate routes safely; recovery under removed roads | Routes are replanned on every road edit; occupancy and reservations are separate. Defined recovery for a vehicle on a removed road, and overlays, to do |
| Congestion/wait-reason overlays, alerts for cycles or blocked destinations, manual recovery | Wait reasons on every hauler, a deadlock alert in the planning view; removing or reassigning a hauler breaks a loop. Overlays to do |
| Couriers and heavy haulers with different lanes and ramps | To do |
| **Gate** | Not yet |

## Slice 1: lanes, junctions, reservations (2026-11-13)

### What exists

`Game/Roads` (engine-free) derives an `FLaneGraph` from the roads whenever they change. Nothing new
is saved: lanes, nodes and reservations are rebuilt from the roads and the haulers' positions.

- **Nodes.** Road ends within 1 m are one node (the milestone 1 rule). Three or more ends make a
  **junction**; two make a joint (a bend or straight continuation); one is a dead end.
- **Directed lanes.** A two-lane road carries one lane each way, a quarter of the width right of
  the centre line (right-hand traffic); a one-way road carries both lanes one way; a one-lane road
  is a single centred one-way lane. Lanes stop short of each node by its radius (3.5 m at a
  junction, 2.5 m at a joint, none at a dead end, never more than 40 % of a road) so the turn
  through it fits.
- **Connectors.** A short curve across a node from each incoming lane to each outgoing lane of
  another road; a dead end also has a U-turn.
- **Routes.** Shortest path over lanes and connectors. A hauler leaves a stop by an off-road leg (at
  most 16 m, as before) to a lane starting at a road end that is *not a junction* (nobody drives
  off-road into a crossing), and arrives the same way. A hauler standing on a road starts in the
  lane running its way.

`Game/Hauler` drives the routes:

- **Kinematics.** 1.5 m/s² acceleration, 3 m/s² braking; slower uphill (more so loaded) and through
  junction turns (3.5 m/s).
- **Following.** A hauler always keeps the distance it needs to stop 2 m behind the rear of the
  hauler ahead in its lane (braking distance plus its 6 m length), so haulers visibly queue nose to
  tail.
- **Reservations.** Junction nodes, lanes too short to wait on (under 9 m), and the bay of each stop
  are exclusive zones. Within braking distance of the next zone a hauler asks for everything up to
  the next lane it may wait on, plus room for its whole length on that lane past the junction (or
  up to its stop), all or nothing: **reserve-through**, so it never stops inside a junction. A zone
  is freed when the hauler's rear leaves it. Simultaneous requests go first come, first served,
  then by lower ID.
- **One hauler at a stop.** The stop's bay replaces milestone 1's per-stop queue: the next hauler
  waits on the road, behind the junction or road end, until the bay is free.
- **Wait reasons.** `following #2`, `waiting for junction (#3 crossing)`, `waiting for room past the
  junction (#3 in the way)`, `queued at Depot #5 (#2 there)`, `waiting for #2 to clear the road end`.
  The roof light is amber for these, red for no route or a deadlock.
- **Deadlocks.** Haulers stopped for 4 s, each waiting on the next in a loop (zone holders, haulers
  in the way, the hauler ahead), are reported, not prevented: `deadlocked: waiting in a loop with
  #2, #3 - remove or reassign one`, those queued behind it `stuck behind a deadlock`, and a
  `DEADLOCK` alert in the planning view. Removing or reassigning one hauler breaks it.

A junction's radius grows as its arms close up (2.75 m / tan(half the narrowest angle) + 1.5 m,
from 3.5 to 8 m), so a hauler waiting at one arm's stop line is clear of traffic turning between the
others; at a right-angled crossing it is 4.25 m. A hauler queued for a busy stop also holds back
until its footprint is clear of the hauler standing there (which may stand across the road end), but
never so far that its rear stays in the junction behind. The structures actor draws a pad and a stop
line at each lane entering a junction.

### Test site

The two milestone 1 loops now share a right-angled crossroads in the yard: the south arm runs to
the pit-head depot and the east arm towards the ore depot (the ore loop), the north arm to the ingot
depot and the west arm to the far depot (the ingot loop). Every arm is long enough for a hauler to
wait on clear of the junction; the gate still removes and rebuilds the pit-head (south) arm. The site tour's `14_crossing` shot adds a second hauler to each loop, stocks both
sources and waits for a hauler held at the junction:

![The crossing: a loaded hauler waits at its stop line while another turns through](milestone_2/14_crossing.png)

### Verification

- `Automation RunTests Stellar`: **39 of 39 pass**, six of them new (`Stellar.Traffic.*`):
  - `LaneGeometry`: lane count, direction and right-hand offset on two-way, one-way two-lane and
    one-lane roads; joints and junctions trim lanes by their radius (4.25 m at right angles, over
    7 m for arms 22 degrees apart); short lanes are flagged.
  - `JunctionConnectivity`: a four-arm crossing has 12 connectors through it (no U-turns) and a
    U-turn at each dead end, each joining a lane end to a lane start; a route crosses it reserving
    it, keeps right, and reserves the bays at both ends; no off-road leg reaches a junction.
  - `HeadOn`: two haulers leave the ends of one road together and pass a lane apart (3.02 m between
    centres), never in the same lane, never stopping or crawling mid-road.
  - `Crossing`: the site's crossroads with two haulers on each loop for ten minutes: 10 trips on
    each loop, 1,496 ticks of haulers waiting for the junction, and never two in the junction,
    never one stopped in it, never two bodies touching (6 x 2.5 m footprints, from 30 s in, once
    the pairs built at one stop have pulled apart), ore and ingots conserved on every tick.
  - `Following`: five haulers on one loop: up to three nose to tail in one lane, 238 ticks of
    `following`, the tightest same-lane gap exactly the 8 m standing gap (6 m length + 2 m), no
    bodies touching after the start, all 400 ore delivered, conserved on every tick.
  - `Deadlock`: three haulers on a one-way triangle, each needing room on the lane the next stands
    on: one deadlock of all three reported, each says `deadlocked`, each stopped short of its
    corner; removing one clears it and the others drive on.
  - The milestone 1 hauler tests pass on lanes; `Queue` now starts its second hauler in its lane
    (a hauler left on the centre line is not seen by traffic until it reaches its lane) and checks
    that the queued hauler never overlaps the other (3.0 m closest, a lane apart).
- `-gate=<dir>` (milestone 1's gate): **all 20 checks pass**, including the disconnect ("no route to
  Depot #3: no road connects it"), reconnect, exact save/load mid-trip and iron conserved on all
  5,188 frames.
- `-shots=<dir> -only=site`: all eight site shots render, including the new `14_crossing`.

These ran from a temporary worktree of this branch with the slice's files copied in, because
`Game/Ambience.cpp` (committed with the ambient audio, `b62e346`) declares its own `UU` that clashes
with `Stellar::UU` in the unity build, so the module does not compile in place; the worktree changed
only that line (`using Stellar::UU;`). That fix belongs with the audio work.

### Known limits (next slices)

- A hauler reloaded mid-junction, or replanned there after a road edit, holds no reservation until
  its next zone; a hauler left on a removed road, or standing off its lane (joining it), is not
  seen by traffic until it reaches a lane.
- Two haulers built at the same stop start on the same spot until the first drives off.
- No entry signals, waiting bays, depot entrances or lane classes yet; turn radius, width and
  clearance are not validated against a vehicle.
- Junctions are reserved whole (one hauler at a time); compatible movements could share.
- One-way two-lane roads use both lanes but haulers never change lane.
