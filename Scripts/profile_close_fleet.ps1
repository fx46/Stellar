# Walking-distance fleet benchmark (-closefleet -fleetbench) at 20 and 50 robots, rendered at
# 1600x900 and 100% screen percentage. Waits for an idle GPU before each launch.
# Output: Saved\CloseFleet\<Label>\<count>. Every launch has a timeout (StellarRun.psm1).
param(
    [string]$Engine = 'C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Label = 'close-current',
    [switch]$LegacyWheelUpdates,
    [int[]]$Counts = @(20, 50),
    [int]$TimeoutSeconds = 600
)
$ErrorActionPreference = 'Stop'
if ($Label -notmatch '^[a-zA-Z0-9_-]+$') { throw 'Use a simple benchmark label' }
Import-Module (Join-Path $PSScriptRoot 'StellarRun.psm1') -Force
$context = Initialize-StellarRun -Engine $Engine
Write-Output "Other heavy processes: $(Format-HeavyProcesses (Get-HeavyProcesses))"
foreach ($count in $Counts) {
    if ($count -notin @(20, 50)) { throw 'Close benchmark supports 20 or 50 robots' }
    $directory = New-StellarFolder (Join-Path $context.ProjectRoot "Saved\CloseFleet\$Label\$count")
    $null = Wait-GpuIdle -SampleFile (Join-Path $directory 'gpu-before.txt')
    $extra = @('-closefleet', "-fleetcount=$count", '-ExecCmds=r.ScreenPercentage 100')
    if ($LegacyWheelUpdates) { $extra += '-legacywheelupdates' }
    $run = Invoke-StellarGame -Out $directory -Flag 'fleetbench' -Extra $extra -TimeoutSeconds $TimeoutSeconds -Offscreen
    $check = Test-StellarRun $run
    if (-not $check.Ok) { throw "Close fleet $count failed: $($check.Detail)" }
    $log = Read-StellarText $run.Log
    if ($log -notmatch 'r.ScreenPercentage\s*=\s*"100"') { throw 'Internal resolution not confirmed' }
    $resources = Import-Csv -LiteralPath "$directory\resources.csv"
    if (@($resources | Where-Object { [int]$_.robot_components -ne $count * 6 }).Count) { throw 'Detailed close fleet did not use six components per robot' }
    $rows = Import-Csv -LiteralPath "$directory\presentation.csv"
    foreach ($phase in @('idle', 'moving', 'network_moving')) {
        $phaseRows = @($rows | Where-Object phase -eq $phase)
        if ($phaseRows.Count -lt 60 -or -not (Test-Path -LiteralPath "$directory\$phase.png")) { throw "Missing close phase $phase" }
        if ($phase -ne 'idle' -and @($phaseRows | Where-Object { [int]$_.wheel_instances -eq $count * 8 }).Count -lt 60) { throw "Nearby wheels did not animate in $phase" }
    }
    Write-Output "$Label / $count passed: $($check.Detail)"
}
