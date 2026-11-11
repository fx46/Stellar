# Backlog: audit against the moodboard (2026-11-11)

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
- [ ] **Split `AAstronautPawn` (about 1,275 lines).** It holds input, three camera modes, the brush,
  building, inspection, save/load, toasts and the automation director. The plan's architecture section
  warns against exactly this growth.
- [ ] **Replace one-component-per-box structure visuals.** `AStructuresActor::Box` creates a
  `UStaticMeshComponent` per box (a refinery is about ten). Use one authored Nanite mesh per structure
  type, or instanced meshes with per-instance custom data instead of a material instance per colour.
- [ ] **Open the milestone 0 PR** (milestone 1 item 8 is committed on the branch since 2026-11-11). `Factory.*`, `FactoryTests.cpp` and
  `MILESTONE_1.md` sit uncommitted on `milestone-0`.

## Visual gaps against the moodboard

- [ ] **Worn, heavy machines.** No panel lines, grime, rust streaks or decals. Build a small modular
  kit with a shared wear mask and detail normal.
- [ ] **Smoke and dust.** Today: six drifting cards per machine. Niagara for stack smoke, track dust
  and dig debris.
- [x] **Haze.** Done 2026-11-11: dust height fog with volumetric fog in `AStellarWorld`, faded out
  away from the site, high up and underground (`UpdateHaze`), about +0.05 to +0.17 ms GPU. See
  `visual_pass/fog_*.png`. Still open: height fog is planar in world Z, so the haze only exists within
  about 6-20 km of the start site; anywhere else needs a fog that follows the planet (rebasing the
  world so the camera's up is +Z, or a custom volumetric material). Dust storms not done.
- [ ] **Terrain close-up.** Dunes and mountains read as smooth blobs (`visual_pass/after_eye.png`).
  Add erosion and terracing to the field, scree at slope bases, and an authored detail normal
  (already owed per `MOODBOARD.md`).
- [ ] **Blocky shadow edges on mid-distance slopes** (`after_eye.png`). Measured 2026-11-11: the slopes
  are 1-3 km out (about octree level 6) and the steps match those nodes' cell size, so the faceted
  coarse mesh itself casts them. A shadow normal bias of 2-6 changed nothing. Needs denser geometry at
  that range (a lower split factor, or shadow-only detail) or a softer sun penumbra.
- [ ] **"[VSM] Non-Nanite Marking Job Queue overflow"** appears on screen in the golden hour and
  walking factory shots: many non-Nanite terrain sections covering the shadow map.
- [ ] **Red speckle around the refinery chain** (`milestone_1/11_refinery_chain.png`). Not the fill
  colour: most likely the yard's cut rim behind the chain exposing sandstone and its thin iron-ore
  sheets (`FPlanetField::Geology`), which read as a stain. Confirm, then soften shallow-cut rock or move
  the chain off the rim.
- [ ] **Cavern palette.** The cavern shot is flat grey under the lamp, dominated by the brush ring.
  The board wants teal work lights and lava-red cores: structure work lights, emissive ore veins, cave
  fog.
- [ ] **Nothing moves.** Scale on the board comes from convoys, walkers and aircraft. Even a looped
  rover convoy and blinking megastructure lights would help.
- [ ] **No audio.** No sound code exists. Machine drones, wind and distance attenuation sell scale
  cheaply.
- [ ] **HUD.** Debug canvas text in the engine's small font. Move to UMG with a retro-futurist style;
  give the planning view glowing link and port overlays.
- [x] **Grading.** Done 2026-11-11: warm highlights and shadows, slight desaturation and contrast,
  vignette and film grain.
- [ ] **Time of day.** The sun only moves by key; add a slow day cycle.
- [ ] **Section view for underground sites.** `MOODBOARD.md` says it is needed; nothing schedules it.

## Engine use

- [ ] **Terrain on `UProceduralMeshComponent`.** Uploads copy on the game thread, pass no tangents,
  and get no distance fields or Nanite. Evaluate a custom component with its own vertex factory and
  render-thread upload.
- [ ] **Adopt hardware ray-traced Lumen as default.** The 2026-11-10 trial cost 0.1–0.45 ms GPU and
  fixed the cavern light leak ([VISUAL_PERFORMANCE_PASS.md](VISUAL_PERFORMANCE_PASS.md)). Test the
  software-Lumen fallback.
- [ ] **Enhanced Input.** The pawn polls raw keys in about 42 places; nothing is rebindable.
- [ ] **Data assets for structures and recipes.** Types, sizes, ports and recipes are hard-coded enums
  and switches across several files.
- [ ] **World subsystem instead of `AStellarWorld::Get`**, which finds the world actor with an actor
  iterator.
- [ ] **Mass Entity or instancing for fleets**, planned before the 10/50/200 vehicle benchmarks.
- [ ] **More Insights scopes.** Only six exist in the whole module.

## Performance (measure first)

- [x] ~~Terrain shadows on coarse nodes.~~ Measured 2026-11-11 and dropped: a view has about 1,100
  visible nodes (2,900 counted the pool), and turning off shadow casting above octree level 9 or 11
  saved nothing (virtual shadow maps already ignore what is past their ~42 km range). The real cost is
  ~1,100 separate draws: see the custom terrain component item, and merging far nodes.
- [ ] **Vertex memory.** Node meshes carry double-precision `FVector` positions and normals; the
  process sits near 3.8 GB. Use a compact vertex format.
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
