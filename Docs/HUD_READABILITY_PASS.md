# Working-site HUD readability — 2026-11-14

Follow-up to [the excavation frontier](FRONTIER_SLICE.md). The previous canvas text let the new excavation readout overlap selection and diagnostic text. Inspection followed the cursor into stock readouts, while the fleet list could grow vertically with every vehicle. This pass gives those readouts separate, bounded areas of the screen.

## Changes

- Restrained dark instrument panels, muted teal and amber accents, readable spacing, suit/storage/cut progress bars, and a contextual footer.
- Walking status and the drill stay in the left column; pockets, distributed stock and fleet state occupy the right. Structure selection and hover inspection have separate positions in the middle. Diagnostics and controls respect the available vertical space.
- Controls start collapsed; the contextual footer stays visible and **H** opens the full guide. **P** still toggles diagnostics. Construction, selection, survey markers and other gameplay controls retain their behavior.
- Text wraps to panel width, including long unbroken identifiers. **PgUp/PgDn** page pockets and site-stock readouts, preserving access to every item count. Low-resolution layouts bound other row counts and explicitly indicate omitted lines. Selection retains the refinery's input/output and connection readouts at the tested compact size.
- Planning stock, selection and fleet presentation refresh at 4 Hz. The visible fleet list is bounded to four vehicles, with waiting vehicles first and a deadlock summary ahead of the list. Individual vehicle inspection retains the detailed route/status description.
- Text wrapping is cached by card content, width and scale, in a bounded array reused by draw order. Diagnostics collect samples only while visible and sort their recent frame-time window at 4 Hz. These reduce repeated presentation work; this pass does not claim a measured FPS gain.
- Added a `StellarHudDraw` CPU trace scope and a repeatable interface tour, separate from the clean art/performance captures. The tour runs the real drill first, then captures walking, selected-refinery planning and blocked construction with the normal HUD visible.

This retains the existing native canvas/input architecture. A UMG migration, rebindable inputs, interactive fleet management and new port/link overlays remain future work.

## Validation

Editor and standalone Game Development builds pass, and all **44 of 44 existing automation tests pass**. Rendered interface checks cover 1600×900 with diagnostics, 960×540 with diagnostics, and 1280×720 with expanded help. Screenshots cover an operating drill and non-empty stock; this is UI/layout evidence, not another isolated GPU benchmark.

![Walking-height instruments beside the working crawler](hud/walking.png)

![Planning, selection, stock and fleet readouts](hud/planning.png)

[Compact planning view](hud/compact.png) · [Expanded field controls](hud/help.png) · [Blocked construction](hud/construction.png)

## Reproduce

From the Unreal project directory, after building the Editor target:

~~~powershell
& 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' .\Stellar.uproject -game -windowed -ForceRes -RenderOffscreen -ResX=1600 -ResY=900 -frontier=Saved/HudReview -frontierview=interface -hudperf -unattended -nosplash -nosound
~~~

Use `-hudhelp` to exercise the expanded controls instead of `-hudperf`. The tour uses the normal live simulation and writes captures under the chosen scratch output directory, then exits. Its generated timing report is not an alternating old/new HUD performance comparison. Existing clean frontier art/performance captures continue to hide the HUD.
