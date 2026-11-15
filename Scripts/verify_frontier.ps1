param(
    [string]$Engine = 'C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Out = '',
    [switch]$SkipBuild,
    [switch]$RebuildAssets,
    [switch]$Traversal
)
$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$project = Join-Path $projectRoot 'Stellar.uproject'
if (-not $Out) { $Out = Join-Path $projectRoot ('Saved\FrontierPass\verify-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force -Path $Out | Out-Null
if (-not $SkipBuild) {
    & "$Engine\Build\BatchFiles\Build.bat" StellarEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
    if ($LASTEXITCODE -ne 0) { throw 'Editor build failed' }
}
$editor = Join-Path $Engine 'Binaries\Win64\UnrealEditor.exe'
$commandlet = Join-Path $Engine 'Binaries\Win64\UnrealEditor-Cmd.exe'
if ($RebuildAssets) {
    & $commandlet $project -run=pythonscript "-script=$PSScriptRoot\build_frontier_assets.py" -unattended -nosplash -nullrhi "-abslog=$Out\assets.log"
    if ($LASTEXITCODE -ne 0) { throw 'Industrial asset bake failed' }
    & $commandlet $project -run=pythonscript "-script=$PSScriptRoot\build_quarry_assets.py" -unattended -nosplash -nullrhi "-abslog=$Out\quarry-assets.log"
    if ($LASTEXITCODE -ne 0) { throw 'Quarry asset bake failed' }
}
& $commandlet $project '-ExecCmds=Automation RunTests Stellar' '-TestExit=Automation Test Queue Empty' -unattended -nosplash -nullrhi "-abslog=$Out\tests.log"
if ($LASTEXITCODE -ne 0) { throw 'Regression tests failed' }
$testLog = Get-Content -LiteralPath "$Out\tests.log" -Raw
if ($testLog -match 'Test Completed\. Result=\{Fail' -or
    $testLog -notmatch 'Test Completed\. Result=\{Success\}' -or
    $testLog -notmatch 'Automation Test Queue Empty \d+ tests performed') {
    throw 'Regression tests failed or did not complete; Unreal can exit zero despite failed tests'
}
function RunScene([string]$Name, [string]$Flag) {
    $directory = Join-Path $Out $Name
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    $arguments = @($project, '-game', '-windowed', '-ForceRes', '-RenderOffscreen', '-ResX=1600', '-ResY=900',
        '-unattended', '-nosplash', '-nosound', "$Flag=$directory", "-abslog=$directory\game.log")
    $quoted = $arguments | ForEach-Object { '"' + $_.Replace('"', '\"') + '"' }
    $process = Start-Process -FilePath $editor -ArgumentList $quoted -WindowStyle Hidden -PassThru
    $process.WaitForExit()
    if ($process.ExitCode -ne 0) { throw "$Name failed; see $directory\game.log" }
    $sceneLog = Get-Content -LiteralPath "$directory\game.log" -Raw
    if ($sceneLog -match 'TRIAL FAIL:' -or $sceneLog -notmatch 'Automation finished \(') {
        throw "$Name reported a failed or incomplete live run; see $directory\game.log"
    }
    if ($Name -eq 'frontier' -and (Get-Content -LiteralPath "$directory\gate_report.md" -Raw) -notmatch 'ALL PASS') {
        throw 'Frontier gate report did not pass'
    }
}
RunScene 'frontier' '-frontier'
RunScene 'industrial-gate' '-gate'
RunScene 'quick-benchmark' '-quickbench'
if ($Traversal) { RunScene 'traversal' '-trial' }
Write-Output "Verification output: $Out"
Write-Output 'Inspect the fixed screenshots and record GPU contention before interpreting frame timings.'
