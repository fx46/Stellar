# Quarry environment A/B: alternates -noquarrydress (A, before) and the dressed quarry (B) at two
# fixed views (-frontierview=compare), after one warm-up run of each. -IncludeGates also runs the
# full frontier gate on the control scene and the overview capture. Records GPU state before each
# launch when nvidia-smi is available. Every launch has a timeout (StellarRun.psm1).
param(
    [string]$Engine = 'C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Out = '',
    [ValidateRange(1, 5)][int]$Pairs = 3,
    [switch]$IncludeGates,
    [int]$TimeoutSeconds = 420
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'StellarRun.psm1') -Force
$context = Initialize-StellarRun -Engine $Engine
if (-not $Out) { $Out = Join-Path $context.ProjectRoot ('Saved\QuarryComparison\' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
$outputPath = New-StellarFolder $Out
$sensor = Get-Command nvidia-smi.exe -ErrorAction SilentlyContinue
Write-Output "Other heavy processes: $(Format-HeavyProcesses (Get-HeavyProcesses))"
function RunQuarry([string]$Name, [bool]$Legacy, [string]$View) {
    $directory = New-StellarFolder (Join-Path $outputPath $Name)
    if ($sensor) { & $sensor.Source --query-gpu=utilization.gpu,clocks.gr,memory.used --format=csv | Set-Content -LiteralPath "$directory\gpu_before.txt" }
    $extra = @()
    if ($View) { $extra += "-frontierview=$View" }
    if ($Legacy) { $extra += '-noquarrydress' }
    $run = Invoke-StellarGame -Out $directory -Flag 'frontier' -Extra $extra -TimeoutSeconds $TimeoutSeconds -Offscreen
    $shots = if ($View -eq 'compare') { @('01_daylight', '08_rock_contact') } elseif ($View -eq 'overview') { @('00_overview') } else { @() }
    $report = if ($View) { '' } else { 'gate_report.md' }
    $check = Test-StellarRun $run -Screenshots $shots -Report $report
    Write-Output "$Name $($check.Detail)"
    if (-not $check.Ok) { throw "$Name failed; see $($run.Log)" }
}
RunQuarry 'WarmA' $true 'compare'
RunQuarry 'WarmB' $false 'compare'
foreach ($pair in 1..$Pairs) { RunQuarry "A$pair" $true 'compare'; RunQuarry "B$pair" $false 'compare' }
if ($IncludeGates) { RunQuarry 'BaselineGate' $true ''; RunQuarry 'Overview' $false 'overview' }
Write-Output "Comparison output: $outputPath"
Write-Output 'Check pre-launch GPU load and run stability before interpreting timings. The control uses fresh authored starts.'
