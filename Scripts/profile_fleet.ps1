param(
    [string]$Engine='C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Label='current',
    [switch]$SkipBuild,
    [switch]$Render,
    [switch]$DisablePoseCache
)
$ErrorActionPreference='Stop'
if($Label -notmatch '^[a-zA-Z0-9_-]+$'){throw 'Use a simple benchmark label'}
$projectRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$project=Join-Path $projectRoot 'Stellar.uproject'
$out=Join-Path $projectRoot "Saved\FleetScaling\$Label"
New-Item -ItemType Directory -Force -Path $out | Out-Null
if(-not $SkipBuild){
    & "$Engine\Build\BatchFiles\Build.bat" StellarEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
    if($LASTEXITCODE -ne 0){throw 'Build failed'}
}
& "$Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project '-ExecCmds=Automation RunTests Stellar.Benchmark.FleetScaling' '-TestExit=Automation Test Queue Empty' "-fleetlabel=$Label" -unattended -nosplash -nullrhi "-abslog=$out\cpu.log" *> "$out\console.log"
if($LASTEXITCODE -ne 0){throw 'CPU benchmark failed'}
$log=Get-Content -LiteralPath "$out\cpu.log" -Raw
if($log -match 'Result=\{Fail' -or $log -notmatch 'Test Completed\. Result=\{Success\}' -or $log -notmatch 'Automation Test Queue Empty 1 tests performed'){throw 'CPU benchmark failed or incomplete'}
Write-Output 'CPU fleet benchmark passed'
foreach($count in @(100,500)){
    $mode=if($Render){'render'}else{'cpu'}
    $directory=Join-Path $out "presentation-$count-$mode"
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    if($Render){
        $gpu=& nvidia-smi --query-gpu=utilization.gpu --format=csv,noheader,nounits
        if($LASTEXITCODE -ne 0 -or [int]($gpu | Select-Object -First 1) -gt 5){throw 'GPU is busy; a clean rendered benchmark needs <=5% prelaunch utilization'}
        $gpu | Set-Content -LiteralPath "$directory\gpu-before.txt"
    }
    $arguments=@($project,'-game','-windowed','-ForceRes','-RenderOffscreen','-ResX=1600','-ResY=900',
        '-unattended','-nosplash','-nosound',"-fleetbench=$directory","-fleetcount=$count","-abslog=$directory\game.log")
    if($DisablePoseCache){$arguments+='-nofleetposecache'}
    if(-not $Render){$arguments+='-nullrhi'}
    $quoted=$arguments | ForEach-Object {'"'+$_.Replace('"','\"')+'"'}
    $process=Start-Process -FilePath "$Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $quoted -WindowStyle Hidden -PassThru
    $process.WaitForExit()
    $log=Get-Content -LiteralPath "$directory\game.log" -Raw
    if($process.ExitCode -ne 0 -or $log -match 'TRIAL FAIL:' -or $log -notmatch 'Automation finished \('){throw "Presentation $count failed or incomplete"}
    if(-not (Test-Path -LiteralPath "$directory\presentation.csv")){throw "Presentation $count produced no data"}
    $samples=Import-Csv -LiteralPath "$directory\presentation.csv"
    foreach($phase in @('idle','moving','network_moving')){
        if(@($samples | Where-Object phase -eq $phase).Count -lt 2){throw "Presentation $count missed samples for $phase"}
        if($Render -and -not (Test-Path -LiteralPath "$directory\$phase.png")){throw "Presentation $count missed screenshot $phase"}
    }
    Write-Output "Presentation $count ($mode) passed"
}
Write-Output "Fleet profile: $out"
