param(
    [string]$Engine='C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Out='',
    [switch]$SkipBuild,
    [switch]$SkipTests,
    [switch]$RegressionGate
)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$project=Join-Path $projectRoot 'Stellar.uproject'
if(-not $Out){$Out=Join-Path $projectRoot ('Saved\FloorAreas\verify-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))}
$Out=[IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force -Path $Out | Out-Null
if(-not $SkipBuild){
    foreach($target in @('StellarEditor','Stellar')){
        & "$Engine\Build\BatchFiles\Build.bat" $target Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
        if($LASTEXITCODE -ne 0){throw "$target build failed"}
    }
}
if(-not $SkipTests){
    & "$Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project '-ExecCmds=Automation RunTests Stellar' '-TestExit=Automation Test Queue Empty' -unattended -nosplash -nullrhi "-abslog=$Out\tests.log" *> "$Out\tests-console.log"
    $log=Get-Content -LiteralPath "$Out\tests.log" -Raw
    if($LASTEXITCODE -ne 0 -or $log -match 'Result=\{Fail' -or $log -notmatch 'Automation Test Queue Empty \d+ tests performed' -or $log -notmatch 'Result=\{Success'){throw 'Full suite failed or did not finish'}
}
foreach($size in @(@(1600,900),@(960,540))){
    $directory=Join-Path $Out "floor-$($size[0])"
    $arguments=@($project,'-game','-windowed','-ForceRes','-RenderOffscreen',"-ResX=$($size[0])","-ResY=$($size[1])",'-unattended','-nosplash','-nosound',"-floorarea=$directory","-abslog=$directory\game.log")
    $quoted=$arguments | ForEach-Object {'"'+$_.Replace('"','\"')+'"'}
    $process=Start-Process -FilePath "$Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $quoted -WindowStyle Hidden -PassThru
    $process.WaitForExit()
    $log=Get-Content -LiteralPath "$directory\game.log" -Raw
    if($process.ExitCode -ne 0 -or $log -match 'TRIAL FAIL:' -or $log -notmatch 'TRIAL PASS:' -or $log -notmatch 'Automation finished \('){throw "Floor $($size[0]) failed or incomplete"}
    foreach($shot in @('floor_01_preview','floor_02_workshop','floor_03_budget','floor_04_worksite','floor_05_scale')){
        if(-not (Test-Path -LiteralPath "$directory\$shot.png")){throw "Floor missed $shot"}
    }
    Write-Output "Floor $($size[0]) passed"
}
if($RegressionGate){
    & "$PSScriptRoot\verify_workshop.ps1" -Engine $Engine -SkipBuild -SkipTests -RegressionGate -Out (Join-Path $Out 'regression')
}
Write-Output "Floor verification: $Out"
