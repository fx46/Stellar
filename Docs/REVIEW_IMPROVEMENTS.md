# Unreal review improvements

Implemented November 2, 2026, on the current Unreal checkout. The original milestone report remains unchanged.

> **Note, 2026-11-09:** single-step terrain undo (Ctrl+Z) and terrain fluids were later removed,
> together with `Stellar.Review.FluidValidation` and the undo and water checks in
> `Stellar.Review.SaveTransaction` (its corrupt-section case now damages the structures
> section). The undo and water items below describe the code as it was on November 2.

## Changes

- Check temporary-save writing, previous-save backup and final replacement. Automatically recover a damaged or absent primary from `.bak`, preserving that recovered backup on the next save. Commit pending terrain edits and their mining payout before snapshotting.
- Validate bounded, independent save sections and required tags before changing the world. Stage fluid regions off the actor, reject bad dimensions/counts/non-finite values, and retain the previous world on failed load. Read older save and structure versions.
- Stage terrain mesh resources under a 2 ms / 32-node upload budget, with the old cut visible until the new one is complete. Swap section visibility rather than recreating every render proxy; clear retired resources over subsequent frames. An individual upload or the visibility swap can exceed the budget.
- Reuse brush geometry and arrays; reproject after meaningful aim/terrain changes, with a separate progress section. Keep water totals incrementally rather than scanning fluid cells in the HUD.
- Include the actual foundation, depot and beacon solids in density-based astronaut collision and construction rays. Use rectangular footprint overlap tests, allow adjacent pads, align snapped pad heights, and allow depots on foundations.
- Save beacon names and draw waypoint labels with surface distance. Provide an inline naming dialog with Enter/escape behavior.
- Show grade target height, signed cut/fill offset and slope.
- Add single-step terrain undo, restoring pre-bite terrain, inventory, fractional mining credit, suit power and water/springs together. Notify terrain observers and invalidate only changed mesh bounds. Loading clears undo history.
- Record continuous wall-clock trial frames, phase labels, p50/p95/p99/max and `frames.csv`, including travel, digging, screenshot capture, revisits, save/clear and load.

## Controls

| Control | Behavior |
|---|---|
| B in construction mode | Toggle snapping: pads 8 m, other structures 1 m, rotation 15 degrees |
| N with a selected/hovered beacon | Rename (up to 64 characters); Enter saves, Escape cancels |
| Ctrl+Z | Undo the last terrain edit and its coupled state |
| Ctrl+RMB | Existing grading action, now with target/cut-fill/slope readouts |

Undo is a single pre-bite snapshot, not a history stack. Restoring water rewinds later water simulation to that snapshot. Structure placement is independent of terrain undo.

## Validation

- Unreal Editor Development Win64 build succeeds.
- Full Stellar suite: 16 tests passed. Focused tests also passed after adding real adjacent-pad and depot-on-foundation placement checks.
- New `Stellar.Review.ConstructionCollision`: walking into depots, landing on slabs, roof tracing, adjacent footprint checks and beacon name persistence.
- New `Stellar.Review.FluidValidation`: cached totals against dense sums, conservation, round trips, rejection before invalid-dimension allocation.
- New `Stellar.Review.SaveTransaction`: pending-bite saves, consistent undo, failed-load world preservation, malformed fluid and missing-player sections, backup recovery and failed final replacement reporting. The deliberately blocked replacement registers its expected file-manager error.

Rendered tests used a 1600x900 Development game on RTX 5080 / Ryzen 7 9800X3D. These are current measurements, not a controlled speedup comparison with the older milestone build.

| Trial | Overall p50 / p95 / p99 | Maximum frame | Memory gate |
|---|---|---|---|
| [Five laps](review/trial_five_laps.md) | 3.64 / 7.00 / 15.41 ms | 699.90 ms | Failed: up to +124 MB in the final lap |
| [Eight laps, with residency diagnostics](review/trial_eight_laps.md) | 3.81 / 8.90 / 16.33 ms | 1053.36 ms | Passed: at most +9 MB in the final lap |

The extended run passed all existing gates without increasing the 50 MB memory threshold. Terrain components stabilized at 2,939 and cached surface nodes at 24,076; final process memory was about 3.8 GB. Per-stop p95, including travel and digging, was at most 7.6 ms. Streaming ranged from roughly 0.2 to 5 seconds. The shorter run shows that process-memory warm-up can exceed five laps on this machine.

Phase samples from the extended run: travel max 50.6 ms, digging max 15.2 ms, revisits max 69.8 ms, screenshot capture max 501.6 ms, save/clear max 671.2 ms and load max 1053.4 ms. Save/load remain synchronous; this work fixes consistency and reporting rather than eliminating disk/restore hitches. Screenshot readback is a separate test cost. Raw samples remain under `Saved/ReviewTrialExtended/frames.csv`.

Interactive UI validation: the computer-use app approval timed out before any input was sent. The beacon dialog compiled, and beacon naming/persistence were tested through the data layer; Enter/Escape interaction still needs a manual click-through. The rendered terrain/HUD screenshots were inspected.

## Reproduce

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" StellarEditor Win64 Development -Project="$PWD\Stellar.uproject" -WaitMutex -NoHotReloadFromIDE
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Stellar.uproject" -ExecCmds="Automation RunTests Stellar" -TestExit="Automation Test Queue Empty" -unattended -nosplash -nullrhi
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\Stellar.uproject" -game -windowed -ResX=1600 -ResY=900 -triallaps=8 -trial="$PWD\Saved\ReviewTrialExtended"
```
