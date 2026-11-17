# Ground dressing layout refresh — 2026-11-15

The old cache compared the number of structures. Relocating a structure, or replacing one between refreshes, could keep that count unchanged and leave rubble visible inside its footprint.

`FStructureSet` now provides a transient geometry revision, advanced by add/remove/relocate and deserialization. Quarry dressing compares that revision at its existing 4 Hz refresh; explicit world restoration still invalidates the cache. Label changes do not invalidate geometry. The revision is derived state and adds no fields to the save payload.

## Reproduction and verification

A focused live-scene check moved an existing survey beacon over a visible fragment without changing structure count. Before the fix, the log reported:

```text
LogStellar: TRIAL FAIL: moving a structure over rubble refreshes dressing without changing structure count
LogStellar: TRIAL PASS: moving the structure away restores the covered dressing
```

After the fix, actual instance visibility passed relocation, removal of that cover, same-count replacement and restoration:

```text
LogStellar: TRIAL PASS: moving a structure over rubble refreshes dressing without changing structure count
LogStellar: TRIAL PASS: moving the structure away restores the covered dressing
LogStellar: TRIAL PASS: same-count structure replacement refreshes covered rubble
LogStellar: TRIAL PASS: restoring the original layout restores dressing after replacement
```

The fixtures restore the original structure model before the game resumes. The complete verification then passed all 46 automation tests, all 25 frontier checks, the existing industrial gate and the quick traversal benchmark. Editor and standalone Game Development builds passed. The industrial gate recorded zero iron drift over 7,928 frames. [Full frontier gate](gate_report.md) · [Industrial gate](industrial_gate.md).

## Verification runner

The before-fix process returned exit code zero despite its failed live check. Both verification scripts now inspect failure/completion markers; the frontier runner also requires a passing gate report, and the comparison runner requires its expected screenshots. The actual verification wrapper was additionally exercised with a mocked zero-exit process and captured failed, passing and truncated logs: failed/incomplete runs were rejected and the passing run was accepted.

Reproduce the focused scene after building with `-frontier=Saved/LayoutCheck -frontierview=layoutcheck`. Inspect `TRIAL PASS`/`TRIAL FAIL` in the output log. The `frontier` stage of `Scripts/verify.ps1` includes these checks and validates the reports.
