# Player cut plans — 2026-11-15

The installed quarry drill now has a player-controlled feed endpoint. Open **J**, adjust feed travel with the **wheel**, **LMB** to commit, then **K** to run. **RMB / Esc / J** cancels the draft and restores the previous run/pause setting. New sessions start with the drill paused. O/F/T/Home cancels the draft before switching tools or views.

The bore stays **8 m in diameter**, on the installed rig's fixed axis, within **14 m of feed travel**. Feed travel measures the cutter centre's advance; the preview includes the spherical cutter's endcaps. It is not a claim that a 2 m feed plan removes only a 2 m long cylinder. Cyan wire geometry shows the planned swept bore through rock; a separate dimension line marks the feed distance. The panel distinguishes the draft endpoint from the committed plan in the left instrument. Invalid/pending confirmation turns the guide orange and shows the reason.

![Eight metre feed draft, 1600×900](cut_plans/survey_full.png)

![Compact survey, 960×540](cut_plans/survey_compact.png)

## Execution and saved state

Confirm validates reach, existing progress, physical chute depots, pending terrain/grading and save/load state. It changes only the endpoint and leaves the drill paused. It does not rebuild the quarry, add deposits, place roads/bins or reset freight, fractional mining credit or progress. A final partial feed step stops exactly at a chosen endpoint that is not a multiple of 0.35 m. A completed short plan can be extended from its existing progress. Existing buffer reservations, hauling and processing remain in force.

`FrontierSite.cpp` holds authored terrain, access roads/bins and surveyed-deposit bootstrap/restore. The live executor and transient `UAstronautExcavationTool` do not call that setup when editing or committing a plan. The tool has no independent tick; the projected guide is drawn only while a draft is open. Existing stock/fleet refresh and card-layout caching are retained. No new FPS or GPU cost claim is made.

Save version **3** stores the endpoint in a separately versioned **XPLN** section and retains the legacy **FRNT** payload. Version 1/2 saves without a plan keep the original 14 m endpoint. Reads validate plan/progress together regardless of section order; version 3 rejects a missing or invalid endpoint rather than silently extending the cut. Older binaries reject v3 files. Save/load cancels transient drafts before capture/application, preserving the committed plan. Verification uses scratch saves under `Saved/CutPlans`; the player's save slot is untouched.

## Validation

- Editor and Game Win64 Development builds pass. This is not a cooked/package validation.
- **49/49 automated tests pass**, including bounds/nonfinite values, final partial steps, completed-plan extension, real compressed save round-trip, section-order independence, v2 migration and invalid/missing plan rejection.
- **21/21 live survey checks pass at each resolution**: 1600×900 and 960×540. The same component methods used by input drive real terrain transactions. A two metre plan stops exactly, removes real rock, produces freight, blocks confirmation while a terrain transaction is pending, and preserves progress/volume/freight through draft, extension and reload. [Recorded checks](cut_plans/checks.md).
- Existing full excavation and industrial hauling regressions: see [recorded checks](cut_plans/checks.md).
- The full and compact rendered draft/extension captures were inspected. No new performance A/B was needed; the existing clean quarry comparison remains the performance evidence.

Reproduce:

```powershell
.\Scripts\verify.ps1 -Only build,tests,cutplans,frontier,gate -Compact
```

This builds both targets, runs the complete test suite, captures both survey resolutions, then runs the established excavation and industrial gates. It checks completion/failure log markers because Unreal can exit zero on incomplete/failed automation.

## Deferred rig-placement increment

The user's subsequent priority revision puts [small robots, foundation networks and visuals/performance](SMALL_ROBOT_DIRECTION.md) first. The rig-placement scope below remains later work.

This gives the player control of the installed rig's cut; its location, direction, diameter and loading layout remain authored. Next, persist a deployable rig pose and validate its ground support, swept footprint, loading access and construction cost before exposing free placement. General assembly, multiple rigs and generated routing are later work. Terrain strata/LOD transitions and broader material variation also remain visual gaps against the moodboard.
