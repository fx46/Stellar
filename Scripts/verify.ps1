<#
.SYNOPSIS
Builds Stellar, runs the tests and the automated game runs, and prints one summary table.

.DESCRIPTION
Stages run in a fixed order; pick them with -Only (comma separated). Default: build, tests, gate, starter.

  build     Build StellarEditor and Stellar (Win64 Development).
  assets    Regenerate project-owned assets with the Scripts\build_*.py generators (-AssetScripts).
  tests     All automation tests (Stellar.*), headless.
  gate      Milestone 1 delivery gate (-gate): report.md must say ALL PASS.
  starter   Assembly yard and cargo-program editor (-yard), 1600x900.
  frontier  Quarry excavation gate (-frontier): gate_report.md ALL PASS and nine views.
  cutplans  Player cut-plan survey (-frontier -frontierview=cutplan).
  floors    Floor areas and the twenty-robot worksite (-floorarea).
  workshop  Workshop robots and panel network (-workshop).
  network   Branch splitting and ramp editing (-networkedit).
  tour      Screenshot tour (-shots), from eye height to 30 km. Slow.
  quick     45-second frame-time benchmark (-quickbench). Reports other heavy processes.
  trial     Planetary traversal trial (-trial). Slow.

-Compact also runs the UI stages (starter, cutplans, floors, workshop, network) at 960x540.
Every Unreal launch has a timeout and is killed when it runs over. Output goes to
Saved\Verify\<timestamp> unless -Out is given. Exit code 1 when any stage fails.

.EXAMPLE
.\Scripts\verify.ps1
.\Scripts\verify.ps1 -Only tests,frontier,floors
.\Scripts\verify.ps1 -Only build,tests,gate,starter,frontier,cutplans,floors,workshop,network -Compact
#>
param(
    [string[]]$Only = @('build', 'tests', 'gate', 'starter'),
    [string]$Out = '',
    [string]$Engine = 'C:\Program Files\Epic Games\UE_5.8\Engine',
    [switch]$Compact,
    [string[]]$AssetScripts = @('build_content.py', 'build_audio.py', 'build_visual_assets.py', 'build_frontier_assets.py',
        'build_quarry_assets.py', 'build_robot_assets.py', 'build_workshop_surfaces.py'),
    [double]$TimeoutScale = 1.0
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'StellarRun.psm1') -Force
$context = Initialize-StellarRun -Engine $Engine

$order = 'build', 'assets', 'tests', 'gate', 'starter', 'frontier', 'cutplans', 'floors', 'workshop', 'network', 'tour', 'quick', 'trial'
$wanted = @($Only | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().ToLowerInvariant() } | Where-Object { $_ })
$unknown = @($wanted | Where-Object { $order -notcontains $_ })
if ($unknown.Count) { throw "Unknown stage(s): $($unknown -join ', '). Stages: $($order -join ', ')" }
$stages = @($order | Where-Object { $wanted -contains $_ })
$AssetScripts = @($AssetScripts | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })

if (-not $Out) { $Out = Join-Path $context.ProjectRoot ('Saved\Verify\' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
$Out = New-StellarFolder $Out
$results = New-Object System.Collections.Generic.List[object]
function T([int]$Seconds) { [int][math]::Ceiling($Seconds * $TimeoutScale) }

function Add-Result([string]$Stage, $Outcome) {
    $result = if ($Outcome.Ok) { 'PASS' } elseif ($Outcome.TimedOut) { 'TIMEOUT' } else { 'FAIL' }
    $row = [pscustomobject]@{ Stage = $Stage; Result = $result; Seconds = [math]::Round($Outcome.Seconds, 0); Detail = $Outcome.Detail }
    $results.Add($row)
    Write-Host ("{0,-18} {1,-7} {2,5} s  {3}" -f $Stage, $result, $row.Seconds, $row.Detail) -ForegroundColor $(if ($Outcome.Ok) { 'Green' } else { 'Red' })
    if (-not $Outcome.Ok -and $Outcome.Log) { Write-Host "                   log: $($Outcome.Log)" }
}

# One rendered scene: launch, judge, record.
function Scene([string]$Stage, [string]$Flag, [int]$Timeout, [string[]]$Shots = @(), [string[]]$Extra = @(),
               [string]$Report = '', [int]$Width = 1600, [int]$Height = 900, [switch]$NoChecks) {
    $run = Invoke-StellarGame -Out (Join-Path $Out $Stage) -Flag $Flag -Extra $Extra -Width $Width -Height $Height -TimeoutSeconds (T $Timeout) -Offscreen
    Add-Result $Stage (Test-StellarRun $run -Report $Report -Screenshots $Shots -RequireChecks:(-not $NoChecks))
}

# UI stages run at 1600x900, and also at 960x540 with -Compact.
function Sizes([string]$Stage) {
    $list = @(@{ Name = $Stage; W = 1600; H = 900 })
    if ($Compact) { $list += @{ Name = "$Stage-960"; W = 960; H = 540 } }
    $list
}

$heavy = Get-HeavyProcesses
Write-Host "Stellar verify: $($stages -join ', ')"
Write-Host "Project: $($context.Project)"
Write-Host "Output:  $Out"
Write-Host "Other heavy processes at start: $(Format-HeavyProcesses $heavy)"
Write-Host ''
$clock = [Diagnostics.Stopwatch]::StartNew()
$buildFailed = $false

foreach ($stage in $stages) {
    if ($buildFailed -and $stage -ne 'build') {
        $results.Add([pscustomobject]@{ Stage = $stage; Result = 'SKIP'; Seconds = 0; Detail = 'build failed' })
        continue
    }
    switch ($stage) {
        'build' {
            foreach ($target in 'StellarEditor', 'Stellar') {
                $outcome = Invoke-StellarBuild -Target $target -Log (Join-Path (New-StellarFolder (Join-Path $Out 'build')) "$target.log") -TimeoutSeconds (T 1800)
                Add-Result "build $target" $outcome
                if (-not $outcome.Ok) { $buildFailed = $true; break }
            }
        }
        'assets' {
            foreach ($script in $AssetScripts) {
                Add-Result "assets $([IO.Path]::GetFileNameWithoutExtension($script))" (Invoke-StellarPython -Script $script -Out (Join-Path $Out 'assets') -TimeoutSeconds (T 1200))
            }
        }
        'tests' { Add-Result 'tests' (Invoke-StellarTests -Out (Join-Path $Out 'tests') -TimeoutSeconds (T 900)) }
        'gate' {
            Scene 'gate' 'gate' 300 -Report 'report.md' -Shots 'gate_0_mining', 'gate_1_chain_running', 'gate_2_disconnected', 'gate_3_after_load'
        }
        'starter' {
            # -yard uses the normal startup choice rather than forcing the starter scenario.
            foreach ($s in (Sizes 'starter')) { Scene $s.Name 'yard' 300 -Width $s.W -Height $s.H -Shots 'yard_01_walking', 'yard_02_program', 'yard_03_planning' }
        }
        'frontier' {
            Scene 'frontier' 'frontier' 420 -Report 'gate_report.md' -Shots '01_daylight', '02_golden_hour', '03_service_deck', '04_planning',
                '05_cavern', '06_valley', '07_hauler', '08_rock_contact', '09_spoil_storage'
        }
        'cutplans' {
            foreach ($s in (Sizes 'cutplans')) {
                Scene $s.Name 'frontier' 300 -Width $s.W -Height $s.H -Extra '-frontierview=cutplan' -Shots 'cutplan_01_draft', 'cutplan_02_extension'
            }
        }
        'floors' {
            foreach ($s in (Sizes 'floors')) {
                Scene $s.Name 'floorarea' 420 -Width $s.W -Height $s.H -Shots 'floor_01_preview', 'floor_02_workshop', 'floor_03_budget', 'floor_04_worksite', 'floor_05_scale'
            }
        }
        'workshop' {
            foreach ($s in (Sizes 'workshop')) { Scene $s.Name 'workshop' 420 -Width $s.W -Height $s.H -Shots 'workshop_01_robot', 'workshop_02_bench', 'workshop_03_network' }
        }
        'network' {
            foreach ($s in (Sizes 'network')) {
                Scene $s.Name 'networkedit' 420 -Width $s.W -Height $s.H -Shots 'edit_01_branch', 'edit_02_ramp', 'edit_03_blocked', 'edit_04_connected'
            }
        }
        'tour' { Scene 'tour' 'shots' 900 -NoChecks -Shots '01_eye', '02_eye_back', '06_high_30km', '07_test_site_planning', '14_crossing' }
        'quick' {
            $before = Get-HeavyProcesses
            $run = Invoke-StellarGame -Out (Join-Path $Out 'quick') -Flag 'quickbench' -TimeoutSeconds (T 240)
            $outcome = Test-StellarRun $run -Report 'report.md' -ReportPattern 'Terrain settled'
            if ($outcome.Ok -and -not (Test-Path -LiteralPath (Join-Path $run.Dir 'frames.csv'))) { $outcome.Ok = $false; $outcome.Detail += '; no frames.csv' }
            if ($outcome.Ok) {
                # Per-phase median frame time from frames.csv (seconds,phase,frame_ms,game_ms,render_ms,rhi_ms,gpu_ms).
                $rows = Import-Csv -LiteralPath (Join-Path $run.Dir 'frames.csv')
                $medians = foreach ($phase in 'site', 'travel', 'far') {
                    $v = @($rows | Where-Object phase -eq $phase | ForEach-Object { [double]$_.frame_ms } | Sort-Object)
                    if ($v.Count) { '{0} {1:N2} ms' -f $phase, $v[[int]($v.Count / 2)] }
                }
                $outcome.Detail = "p50 $($medians -join ', '), $($run.Seconds) s"
            }
            $outcome.Detail += "; other heavy processes: $(Format-HeavyProcesses $before)"
            Add-Result 'quick' $outcome
        }
        'trial' { Scene 'trial' 'trial' 1500 -Report 'report.md' }
    }
}
$clock.Stop()

$total = [math]::Round($clock.Elapsed.TotalSeconds, 0)
$summary = Format-StellarSummary $results
$failed = @($results | Where-Object { $_.Result -ne 'PASS' }).Count
$heavyEnd = Get-HeavyProcesses
$text = "# Stellar verify $(Get-Date -Format 'yyyy-MM-dd HH:mm')`n`n$summary`n`nTotal: $total s. Other heavy processes at start: $(Format-HeavyProcesses $heavy); at end: $(Format-HeavyProcesses $heavyEnd).`n"
Set-Content -LiteralPath (Join-Path $Out 'summary.md') -Value $text -Encoding UTF8
Write-Host ''
Write-Host $summary
Write-Host ''
Write-Host "Total $total s; $(if ($failed) { "$failed stage(s) not passed" } else { 'all stages passed' }). Summary: $(Join-Path $Out 'summary.md')"
if ($heavy -or $heavyEnd) { Write-Host 'Other Unreal, build or Java processes were running: treat timings as indicative only.' }
if ($failed) { exit 1 }
