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
- [ ] **Index structures and factory nodes before the road kit.** `FStructureSet::Find`, `At` and
  `AStructuresActor::Snap` are linear scans; `FFactory::Relink` compares every port against every port
  on each placement, removal or load. Roads mean hundreds of pads. Add an ID map and a spatial hash.
- [ ] **Split `AAstronautPawn` (about 1,275 lines).** It holds input, three camera modes, the brush,
  building, inspection, save/load, toasts and the automation director. The plan's architecture section
  warns against exactly this growth.
- [ ] **Replace one-component-per-box structure visuals.** `AStructuresActor::Box` creates a
  `UStaticMeshComponent` per box (a refinery is about ten). Use one authored Nanite mesh per structure
  type, or instanced meshes with per-instance custom data instead of a material instance per colour.
- [ ] **Commit milestone 1 work and open the milestone 0 PR.** `Factory.*`, `FactoryTests.cpp` and
  `MILESTONE_1.md` sit uncommitted on `milestone-0`.

## Visual gaps against the moodboard

- [ ] **Worn, heavy machines.** No panel lines, grime, rust streaks or decals. Build a small modular
  kit with a shared wear mask and detail normal.
- [ ] **Smoke and dust.** Today: six drifting cards per machine. Niagara for stack smoke, track dust
  and dig debris.
- [ ] **Haze and dust storms.** No exponential height fog or volumetric fog component, only the sky
  atmosphere. Add height fog with volumetrics, and local fog volumes.
- [ ] **Terrain close-up.** Dunes and mountains read as smooth blobs (`visual_pass/after_eye.png`).
  Add erosion and terracing to the field, scree at slope bases, and an authored detail normal
  (already owed per `MOODBOARD.md`).
- [ ] **Blocky shadow edges on mid-distance slopes** (`after_eye.png`): likely coarse LOD nodes
  casting into virtual shadow maps.
- [ ] **Orange stain around graded structures**: the fill material shows as a bright patch around the
  refinery (`milestone_1/11_refinery_chain.png`).
- [ ] **Cavern palette.** The cavern shot is flat grey under the lamp, dominated by the brush ring.
  The board wants teal work lights and lava-red cores: structure work lights, emissive ore veins, cave
  fog.
- [ ] **Nothing moves.** Scale on the board comes from convoys, walkers and aircraft. Even a looped
  rover convoy and blinking megastructure lights would help.
- [ ] **No audio.** No sound code exists. Machine drones, wind and distance attenuation sell scale
  cheaply.
- [ ] **HUD.** Debug canvas text in the engine's small font. Move to UMG with a retro-futurist style;
  give the planning view glowing link and port overlays.
- [ ] **Grading and time of day.** No colour grade; the sun only moves by key. Add a grade and a slow
  day cycle.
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

- [ ] **About 2,900 terrain components, all casting shadows, with a 40 km shadow distance.** The frame
  is CPU-bound; turn off shadows on coarse nodes and consider merging far nodes.
- [ ] **Vertex memory.** Node meshes carry double-precision `FVector` positions and normals; the
  process sits near 3.8 GB. Use a compact vertex format.
- [ ] **Whole-cut swap.** A new cut appears only once every node is uploaded, consistent with the
  0.2–5 s streaming times. Upload near nodes first and swap by subtree.
- [ ] **Load takes about 3.1 s with input held.**
- [ ] **Never tested:** a cooked or packaged build, lower-end hardware, scalability settings (the
  project targets "Maximum" only).

## Hygiene

- [ ] Remove the leftover `AndroidFileServer` block (with its security token) and the `TP_Blank`
  redirects from `Config/DefaultEngine.ini`.
- [ ] Add a `.clang-format`; indentation is mixed in `PlanetTerrainActor.cpp` and `StellarHUD.cpp`.
- [ ] Refresh [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md), which still refers to Godot nodes,
  `Game.cs` and `Drone.cs`.
- [ ] Manual click-through of the beacon rename dialog, recorded as never done in
  [REVIEW_IMPROVEMENTS.md](REVIEW_IMPROVEMENTS.md).
- [ ] A script for build, tests and screenshots; consider CI.
- [ ] Schedule mobile factories and the wider robot module list, which the plan records but has not
  placed in a milestone.
