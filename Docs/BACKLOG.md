# Backlog: audit against the moodboard

Implemented 2026-11-16: [workshop surface quality, nearby fleet measurements and network editing](WORKSHOP_FINISH.md). Clear legacy spans now split at branch sockets, ramp ends have height controls and connection previews, and nearby wheel submission has a measured CPU reduction. Next: raw-ground cost, larger connected production layouts and further terrain/contact art.

Priority revised 2026-11-15: small programmable robots, modular navigation foundations, moodboard-led art and measured fleet performance now lead the next work. See [the revised direction and first art pass](SMALL_ROBOT_DIRECTION.md). The [starter-yard follow-up](STARTER_YARD.md) now supplies the small opening and saved cargo-program editor. The [initial 100/500-unit CPU/traffic pass](FLEET_SCALING.md) adds compact traffic envelopes and pose caching. The [rendered comparison](FLEET_RENDERING.md) confirms parked frame-time gains and continuing CPU movement costs. The [workshop/network follow-up](WORKSHOP_NETWORK.md) now adds a CPU trace/draw counters, the six-component body, snapped panels, optional route/held-zone overlays and eight-robot junction recovery. The [floor-area increment](FLOOR_AREAS.md) adds rectangular service floors, automatic matching-edge connections, selected-program map labels and a tested 20-robot connected site. Next: measured nearby animation, richer material/terrain fidelity, branch/split editing and larger connected fleets. Free placement of giant rigs is deferred.

Updated 2026-11-14: [the excavation-frontier slice](FRONTIER_SLICE.md) supersedes the older headline and motion/cavern notes below. There is now an operating quarry drill with real terrain edits, local ore/spoil bins, road deliveries, a service gallery and stairs, detailed instanced machinery, and a lit cavern service bay. The hauler's tyres/hubs rotate; cargo heaps and compact status indicators reflect state. Primitive stand-ins elsewhere remain scale props.

The visual target still needs continued comparison with the references. Preserve one coherent working site as the review subject. Generic rendering checklists and test counts cannot establish visual completion.

Construction/traffic corrections in this slice: occupied-road removal is refused without refund; occupied loading-bay spawns are refused without charging; loaded/replanned crossing occupants reclaim their node before approaching traffic. A replacement depot can reconnect at a drill's missing physical chute.

HUD follow-up: [readable instruments and responsive layout](HUD_READABILITY_PASS.md) now separate status, excavation, selection, stock and fleet panels. Item readouts are paged, expensive summaries refresh at 4 Hz, and unchanged text layout is cached. The interface still uses the native canvas; UMG, rebindable input and new planning port/link overlays remain open.

Quarry follow-up: [the environment pass](QUARRY_ENVIRONMENT_PASS.md) now supplies editable stepped/chipped faces, 512px rock detail, ground/ledge scree, gravel shoulders and real-bin-driven spoil. The 46-test suite and 25-check live gate pass. The geometry-revision follow-up fixes stale dressing after same-count layout changes. The [first player cut-plan increment](PLAYER_CUT_PLANS.md) now lets the player preview and choose a saved endpoint for the installed rig, with exact stopping and extension. Deferred: persist and validate a freely sited rig, including its footprint and loading access. Terrain LOD/shadow edges and wider material variation remain open.

The historical audit below remains for provenance; its unchecked entries are not an authoritative statement of current implementation.


An audit of the moodboard ([MOODBOARD.md](MOODBOARD.md), [game_moodboard.md](game_moodboard.md)), the
docs, the existing captures, the config and the source on branch `milestone-0`. Nothing was built or
run for it: the performance items are hypotheses from reading the code, to be measured before acting.

Terrain fluids and terrain undo stay out of scope (see the plan's "Scope change, 2026-11-09").

The headline gap: the board asks for **gritty photorealism** and **monumental, sickening scale**,
while the build still reads as clean, flat-coloured boxes on smooth dunes, with nothing moving and
no sound.

## Do first

- [ ] **Decide how vehicles touch the ground, before the hauler (milestone 1, item 10).** Terrain
  components have collision disabled (`APlanetTerrainActor::AcquireComponent`) and the astronaut moves
  against the density field (`CharacterMotion`). Either haulers use the same density-based motion, or
  Chaos collision is cooked for nodes near vehicles. This constrains everything in milestone 2.
- [x] **Index structures and factory nodes before the road kit.** Done 2026-11-11: ID maps and a
  16 m spatial hash; `Stellar.Game.IndexEqualsBruteForce` checks every query against the full scan. `FStructureSet::Find`, `At` and
  `AStructuresActor::Snap` are linear scans; `FFactory::Relink` compares every port against every port
  on each placement, removal or load. Roads mean hundreds of pads. Add an ID map and a spatial hash.
- [x] **Split `AAstronautPawn`.** Done 2026-11-11: views, sculpt tool, build tool, saves and an input
  helper (`PlayerKeys.h`); the pawn is about 535 lines. Build-mode placement through mouse input is
  still not covered by an automated test.
- [x] **Replace one-component-per-box structure visuals.** Done 2026-11-11: instanced batches per
  region and material (test site 38 components to 13). Status lights are still one component each;
  per-instance emissive in `M_IndustrialHQ` would fold them in too.
- [ ] **Open the milestone 0 PR** (milestone 1 item 8 is committed on the branch since 2026-11-11). `Factory.*`, `FactoryTests.cpp` and
  `MILESTONE_1.md` sit uncommitted on `milestone-0`.

## Visual gaps against the moodboard

- [x] **Worn, heavy machines.** Done 2026-11-12: `M_IndustrialHQ` grime band, settled dust, rust and
  water streaks, facade drips, formwork seams and concrete mottling, scaled in metres per box face.
  Still open: decals and authored wear on specific machines; the road slab may want its own dust.
- [x] **Smoke and dust.** Done 2026-11-12: shader-driven instanced puffs (`M_SmokeHQ`, `Game/Plumes`)
  on the stand-ins' stacks and crawler tracks, about +0.1 ms GPU. Niagara was not used: UE 5.8's Python
  API cannot configure emitter modules, so authoring it needs the editor UI.
- [x] **Haze.** Done 2026-11-11: dust height fog with volumetric fog in `AStellarWorld`, faded out
  away from the site, high up and underground (`UpdateHaze`), about +0.05 to +0.17 ms GPU. See
  `visual_pass/fog_*.png`. Still open: height fog is planar in world Z, so the haze only exists within
  about 6-20 km of the start site; anywhere else needs a fog that follows the planet (rebasing the
  world so the camera's up is +Z, or a custom volumetric material). Dust storms not done.
- [ ] **Terrain close-up.** Partly done 2026-11-12 (`visual_pass/terrain_*.png`): `FPlanetField` adds
  crags and gullies on mountain flanks (a 900 m ridged field scaled by the mountain's height),
  warped ~45 m strata terraces in the ranges' cores, terraced mesas and escarpments, and wind-shaped
  dunes on the sandy plain (3.5 m, ~90 m apart, windward slope and steep lee face, sinuous and
  segmented); `RockScatter` gathers scree where the ground rises within 20 m. Bounds stay exact
  (`Stellar.Terrain.HeightBounds`). Dunes above 3.5 m break the start site's flatness test and move
  the site, so raise them only together with `ChooseStartSite`. Still open: an authored detail
  normal (owed per `MOODBOARD.md`); lighter streaming: measured 2026-11-12 (quick A/B against the same build
  without it, three pairs), the rougher field costs nothing at rest, about +0.3 ms render thread while
  flying low and fast, and the terrain takes about 0.5 s (20%) longer to settle after a flight
  (2.2 to 2.7 s).
- [ ] **Blocky shadow edges on mid-distance slopes** (`after_eye.png`). Measured 2026-11-11: the slopes
  are 1-3 km out (about octree level 6) and the steps match those nodes' cell size, so the faceted
  coarse mesh itself casts them. A shadow normal bias of 2-6 changed nothing. Needs denser geometry at
  that range (a lower split factor, or shadow-only detail) or a softer sun penumbra.
- [ ] **VSM non-Nanite marking queue overflow.** With a low sun every terrain section spans many shadow
  pages; the queue overflows into serial marking. Measured 2026-11-12 as no visible cost, and the
  screen message is off (still logged). Terrain shadows now come from cached static draw commands.
  2026-11-13: sections merged by sibling groups (about 1,000 to 465) and the overflow still shows
  at low sun; grandparent groups made it fire every frame. Larger non-Nanite primitives are not the
  fix; Nanite terrain (or a far-field impostor) would be.
- [x] **Red speckle around the refinery chain.** Fixed 2026-11-11: a probe showed the yard floor there
  cut 0.7-1.4 m deep, through the regolith boundary and the thin iron sheets; rock colour now fades in
  over 0.7-2 m of depth.
- [ ] **Cavern palette.** The cavern shot is flat grey under the lamp, dominated by the brush ring.
  The board wants teal work lights and lava-red cores: structure work lights, emissive ore veins, cave
  fog.
- [ ] **Nothing moves.** Scale on the board comes from convoys, walkers and aircraft. Even a looped
  rover convoy and blinking megastructure lights would help.
- [x] **No audio.** Done 2026-11-13: procedural loops from `Scripts/build_audio.py` (`Game/Ambience`).
  The wind is louder up high and muffled underground. The walking factory and the drill crawler
  drone out past a kilometre, and air absorption leaves only a low rumble far off. A refinery hums
  while it works. `stellar.Volume` sets the level. Not done: hauler motors, footsteps, jetpack,
  occlusion behind terrain.
- [ ] **HUD.** Debug canvas text in the engine's small font. Move to UMG with a retro-futurist style;
  give the planning view glowing link and port overlays. The planning inspect text overlaps the
  pockets panel at the top right.
- [x] **Grading.** Done 2026-11-11: warm highlights and shadows, slight desaturation and contrast,
  vignette and film grain.
- [x] **Time of day.** Done 2026-11-11: `stellar.DayMinutes` (off by default).
- [x] **Golden hour foreground.** Done 2026-11-12: at low sun the sky light and exposure lift above
  ground (not in caves), and the sky light fills the dust haze.
- [x] ~~Whole-trial frame times rose by about 0.5 ms~~ between 612494c and 160c191: not a regression.
  Alternating A/B runs on a quiet machine (2026-11-12) show the two builds equal within noise with
  ray tracing off and on, and the current build (hauler, wear) equal to 160c191 within about 0.1 ms on
  every thread. The 0.5 ms was session-to-session drift between two 8-lap trials hours apart. Compare
  builds with `Scripts/quick_ab.ps1` (alternating `-quickbench` runs, about 45 s each), never with
  trials from different sessions.
- [ ] **Section view for underground sites.** `MOODBOARD.md` says it is needed; nothing schedules it.

## Engine use

- [x] **Terrain on `UProceduralMeshComponent`.** Done 2026-11-12: `UTerrainSectionComponent` draws each
  section through the static mesh path (draw commands cached when the section enters the scene);
  -0.2 to -0.4 ms render thread in the quick A/B. Still open: cached (static) ray tracing instances
  - tried, but the terrain then went missing from the ray tracing scene (the cavern sky leak came
  back), probably because pooled sections move; tangents are derived, no distance fields or Nanite.
- [ ] **Cached ray tracing instances for terrain.** Ray tracing still gathers every visible section
  every frame (~0.4 ms on task threads). Caching needs sections that never move once shown (no pooled
  repositioning) and a ray tracing geometry group per section; check the always-resident budget
  warning that registering groups raised (about 130 MiB of 400).
- [x] **Hardware ray-traced Lumen as default.** Done 2026-11-12: +0.1-0.35 ms GPU, fixes the cavern
  light leak, software fallback works (`-noraytracing`). The memory gate failure was one allocator step,
  not ray tracing growth: acceleration structures are identical lap after lap over 12 laps
  (`-trialmemdiag`).
- [ ] **Enhanced Input.** The pawn polls raw keys in about 42 places; nothing is rebindable.
- [ ] **Data assets for structures and recipes.** Types, sizes, ports and recipes are hard-coded enums
  and switches across several files.
- [ ] **World subsystem instead of `AStellarWorld::Get`**, which finds the world actor with an actor
  iterator.
- [ ] **Mass Entity or instancing for fleets**: initial 100/500 CPU fixtures now exist; the [rendered 100/500 fixture](FLEET_RENDERING.md) now identifies continuing CPU movement costs; the first body reduction now lowers 500 robots from 5,500 to 3,000 components, with recorded draw counters and a same-binary comparison. Whole-fleet batching remains open.
- [ ] **More Insights scopes.** Only six exist in the whole module.

## Performance (measure first)

- [x] ~~Terrain shadows on coarse nodes.~~ Measured 2026-11-11 and dropped: a view has about 1,100
  visible nodes (2,900 counted the pool), and turning off shadow casting above octree level 9 or 11
  saved nothing (virtual shadow maps already ignore what is past their ~42 km range). The real cost is
  ~1,100 separate draws: see the custom terrain component item, and merging far nodes.
- [x] **Merge far terrain nodes.** Done 2026-11-13 (`VISUAL_PERFORMANCE_PASS.md`, "Fewer terrain
  sections"): siblings of level 3 and up share a section (about 2.2x fewer sections, no GPU cost, no
  measured frame-time change); nodes known to be empty leave the cut (20-60% fewer resident nodes).
  Bigger groups cost GPU time. Kept node meshes for regrouping take about 47 MB: 16-bit indices per
  node would roughly halve that.
- [x] **Vertex memory.** Done 2026-11-13: the upload path uses float positions and packed tangents
  (`FTerrainMeshPart`), filled on workers; no double-precision vertex arrays remain.
- [ ] **Whole-cut swap.** A new cut appears only once every node is uploaded, consistent with the
  0.2–5 s streaming times. Near-first upload order is pointless while the cut swaps at once, and a
  subtree swap cracks at its border (transition cells depend on neighbour levels), so this needs the
  old and new boundaries stitched.
- [ ] **Load takes about 3.1 s with input held.**
- [ ] **Never tested:** a cooked or packaged build, lower-end hardware, scalability settings (the
  project targets "Maximum" only).

## Hygiene

- [x] Removed the leftover `AndroidFileServer` block and `TP_Blank` redirects (2026-11-11).
- [ ] Add a `.clang-format`; indentation is mixed in `PlanetTerrainActor.cpp` and `StellarHUD.cpp`.
- [ ] Refresh [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md), which still refers to Godot nodes,
  `Game.cs` and `Drone.cs`.
- [ ] Manual click-through of the beacon rename dialog, recorded as never done in
  [REVIEW_IMPROVEMENTS.md](REVIEW_IMPROVEMENTS.md).
- [ ] A script for build, tests and screenshots; consider CI.
- [ ] Schedule mobile factories and the wider robot module list, which the plan records but has not
  placed in a milestone.
