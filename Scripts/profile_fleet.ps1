# 100/500-robot fleet profile: the CPU scaling test (Stellar.Benchmark.FleetScaling), then the
# presentation fixture (-fleetbench) at 100 and 500 robots. CPU-only (-nullrhi) by default;
# -Render draws the scene and first waits for an idle GPU (three readings <= 5%).
# Output: Saved\FleetScaling\<Label>. Every launch has a timeout (StellarRun.psm1).
param(
    [string]$Engine = 'C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Label = 'current',
    [switch]$SkipBuild,
    [switch]$Render,
    [switch]$DisablePoseCache,
    [switch]$LegacyRobotBody,
    [ValidateRange(25, 100)][int]$ScreenPercentage = 100,
    [int]$TimeoutSeconds = 600
)
$ErrorActionPreference = 'Stop'
if ($Label -notmatch '^[a-zA-Z0-9_-]+$') { throw 'Use a simple benchmark label' }
Import-Module (Join-Path $PSScriptRoot 'StellarRun.psm1') -Force
$context = Initialize-StellarRun -Engine $Engine
$out = New-StellarFolder (Join-Path $context.ProjectRoot "Saved\FleetScaling\$Label")
Write-Output "Other heavy processes: $(Format-HeavyProcesses (Get-HeavyProcesses))"
if (-not $SkipBuild) {
    $build = Invoke-StellarBuild -Target StellarEditor -Log (Join-Path $out 'build.log')
    if (-not $build.Ok) { throw "Build failed: $($build.Detail)" }
}
$cpu = Invoke-StellarTests -Out $out -Filter 'Stellar.Benchmark.FleetScaling' -Extra "-fleetlabel=$Label" -Expected 1 -TimeoutSeconds $TimeoutSeconds
Move-Item -Force -LiteralPath $cpu.Log -Destination (Join-Path $out 'cpu.log')
if (-not $cpu.Ok) { throw "CPU benchmark failed: $($cpu.Detail)" }
Write-Output 'CPU fleet benchmark passed'
foreach ($count in @(100, 500)) {
    $mode = if ($Render) { 'render' } else { 'cpu' }
    $directory = New-StellarFolder (Join-Path $out "presentation-$count-$mode")
    $extra = @("-fleetcount=$count")
    if ($DisablePoseCache) { $extra += '-nofleetposecache' }
    if ($LegacyRobotBody) { $extra += '-legacyrobotbody' }
    if ($Render) {
        $samples = @(Wait-GpuIdle -SampleFile (Join-Path $directory 'gpu-before-samples.txt'))
        $samples[-1] | Set-Content -LiteralPath (Join-Path $directory 'gpu-before.txt')
        $extra += "-ExecCmds=r.ScreenPercentage $ScreenPercentage"
    }
    $run = Invoke-StellarGame -Out $directory -Flag 'fleetbench' -Extra $extra -TimeoutSeconds $TimeoutSeconds -Offscreen -NullRhi:(-not $Render)
    $check = Test-StellarRun $run
    if (-not $check.Ok) { throw "Presentation $count failed: $($check.Detail)" }
    if (-not (Test-Path -LiteralPath "$directory\presentation.csv")) { throw "Presentation $count produced no data" }
    $samples = Import-Csv -LiteralPath "$directory\presentation.csv"
    $expectedComponents = $count * $(if ($LegacyRobotBody) { 11 } else { 6 })
    $resources = Import-Csv -LiteralPath "$directory\resources.csv"
    if (@($resources | Where-Object { [int]$_.robot_components -ne $expectedComponents }).Count) { throw "Unexpected robot component count at $count" }
    foreach ($phase in @('idle', 'moving', 'network_moving')) {
        if (@($samples | Where-Object phase -eq $phase).Count -lt 2) { throw "Presentation $count missed samples for $phase" }
        if ($Render -and -not (Test-Path -LiteralPath "$directory\$phase.png")) { throw "Presentation $count missed screenshot $phase" }
    }
    Write-Output "Presentation $count ($mode) passed: $($check.Detail)"
}
Write-Output "Fleet profile: $out"
