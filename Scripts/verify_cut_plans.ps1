param(
    [string]$Engine = 'C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Out = '',
    [switch]$SkipBuild,
    [switch]$SkipTests,
    [switch]$RegressionGate
)
$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$project = Join-Path $projectRoot 'Stellar.uproject'
if (-not $Out) { $Out = Join-Path $projectRoot ('Saved\CutPlans\verify-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force -Path $Out | Out-Null
if (-not $SkipBuild) {
    foreach ($target in @('StellarEditor', 'Stellar')) {
        & "$Engine\Build\BatchFiles\Build.bat" $target Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
        if ($LASTEXITCODE -ne 0) { throw "$target build failed" }
    }
}
if (-not $SkipTests) {
    & "$Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project '-ExecCmds=Automation RunTests Stellar' '-TestExit=Automation Test Queue Empty' -unattended -nosplash -nullrhi "-abslog=$Out\tests.log"
    if ($LASTEXITCODE -ne 0) { throw 'Regression suite failed' }
    $log = Get-Content -LiteralPath "$Out\tests.log" -Raw
    if ($log -match 'Test Completed\. Result=\{Fail' -or $log -notmatch 'Test Completed\. Result=\{Success\}' -or
        $log -notmatch 'Automation Test Queue Empty \d+ tests performed') {
        throw 'Regression suite reported failure or did not finish'
    }
}
function RunScene([string]$Name, [int]$Width, [int]$Height, [string]$Flag, [string[]]$Extra) {
    $directory = Join-Path $Out $Name
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    $arguments = @($project, '-game', '-windowed', '-ForceRes', '-RenderOffscreen', "-ResX=$Width", "-ResY=$Height",
        '-unattended', '-nosplash', '-nosound', "$Flag=$directory", "-abslog=$directory\game.log") + $Extra
    $quoted = $arguments | ForEach-Object { '"' + $_.Replace('"', '\"') + '"' }
    $process = Start-Process -FilePath "$Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $quoted -WindowStyle Hidden -PassThru
    $process.WaitForExit()
    if ($process.ExitCode -ne 0) { throw "$Name failed" }
    $log = Get-Content -LiteralPath "$directory\game.log" -Raw
    if ($log -match 'TRIAL FAIL:' -or $log -notmatch 'TRIAL PASS:' -or $log -notmatch 'Automation finished \(') {
        throw "$Name failed or did not finish; see $directory\game.log"
    }
    if ($Name -like 'survey-*') {
        foreach ($shot in @('cutplan_01_draft.png', 'cutplan_02_extension.png')) {
            if (-not (Test-Path -LiteralPath (Join-Path $directory $shot))) { throw "$Name missed $shot" }
        }
    }
    Write-Output "$Name passed"
}
RunScene 'survey-full' 1600 900 '-frontier' @('-frontierview=cutplan')
RunScene 'survey-compact' 960 540 '-frontier' @('-frontierview=cutplan')
if ($RegressionGate) {
    RunScene 'frontier' 1600 900 '-frontier' @()
    RunScene 'industrial-gate' 1600 900 '-gate' @()
}
Write-Output "Cut-plan verification: $Out"
