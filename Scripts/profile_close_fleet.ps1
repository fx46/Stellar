param(
    [string]$Engine='C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Label='close-current',
    [switch]$LegacyWheelUpdates,
    [int[]]$Counts=@(20,50)
)
$ErrorActionPreference='Stop'
if($Label -notmatch '^[a-zA-Z0-9_-]+$'){throw 'Use a simple benchmark label'}
$projectRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$project=Join-Path $projectRoot 'Stellar.uproject'
foreach($count in $Counts){
    if($count -notin @(20,50)){throw 'Close benchmark supports 20 or 50 robots'}
    $directory=Join-Path $projectRoot "Saved\CloseFleet\$Label\$count"
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    $streak=0;$samples=@()
    for($attempt=0;$attempt -lt 20;$attempt++){
        $reading=& nvidia-smi --query-gpu=utilization.gpu --format=csv,noheader,nounits
        if($LASTEXITCODE -ne 0){throw 'Cannot read GPU utilization'}
        $percent=[int]($reading | Select-Object -First 1);$samples+=$percent
        if($percent -le 5){$streak++}else{$streak=0}
        if($streak -ge 3){break}
        Start-Sleep -Milliseconds 500
    }
    $samples | Set-Content -LiteralPath "$directory\gpu-before.txt"
    if($streak -lt 3){throw 'GPU busy: need three consecutive readings <=5%'}
    $arguments=@($project,'-game','-windowed','-ForceRes','-RenderOffscreen','-ResX=1600','-ResY=900','-unattended','-nosplash','-nosound','-closefleet',"-fleetbench=$directory","-fleetcount=$count","-abslog=$directory\game.log",'-ExecCmds=r.ScreenPercentage 100')
    if($LegacyWheelUpdates){$arguments+='-legacywheelupdates'}
    $quoted=$arguments | ForEach-Object {'"'+$_.Replace('"','\"')+'"'}
    $p=Start-Process -FilePath "$Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $quoted -WindowStyle Hidden -PassThru
    $p.WaitForExit()
    $log=Get-Content -LiteralPath "$directory\game.log" -Raw
    if($p.ExitCode -ne 0 -or $log -match 'TRIAL FAIL:|Failed to compile Material' -or $log -notmatch 'Automation finished \('){throw "Close fleet $count failed"}
    if($log -notmatch 'r.ScreenPercentage\s*=\s*"100"'){throw 'Internal resolution not confirmed'}
    $resources=Import-Csv -LiteralPath "$directory\resources.csv"
    if(@($resources | Where-Object {[int]$_.robot_components -ne $count*6}).Count){throw 'Detailed close fleet did not use six components per robot'}
    $rows=Import-Csv -LiteralPath "$directory\presentation.csv"
    foreach($phase in @('idle','moving','network_moving')){
        $phaseRows=@($rows | Where-Object phase -eq $phase)
        if($phaseRows.Count -lt 60 -or -not (Test-Path -LiteralPath "$directory\$phase.png")){throw "Missing close phase $phase"}
        if($phase -ne 'idle' -and @($phaseRows | Where-Object {[int]$_.wheel_instances -eq $count*8}).Count -lt 60){throw "Nearby wheels did not animate in $phase"}
    }
    Write-Output "$Label / $count passed"
}
