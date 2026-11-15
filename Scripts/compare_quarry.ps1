param(
    [string]$Engine='C:\Program Files\Epic Games\UE_5.8\Engine',
    [string]$Out='',
    [ValidateRange(1,5)][int]$Pairs=3,
    [switch]$IncludeGates
)
$ErrorActionPreference='Stop'
$projectRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$projectPath=Join-Path $projectRoot 'Stellar.uproject'
if(-not $Out){$Out=Join-Path $projectRoot ('Saved\QuarryComparison\'+(Get-Date -Format 'yyyyMMdd-HHmmss'))}
$outputPath=[IO.Path]::GetFullPath($Out)
$editorPath=Join-Path $Engine 'Binaries\Win64\UnrealEditor.exe'
$sensor=Get-Command nvidia-smi.exe -ErrorAction SilentlyContinue
function RunQuarry([string]$Name,[bool]$Legacy,[string]$View) {
    $directory=Join-Path $outputPath $Name
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    if($sensor){& $sensor.Source --query-gpu=utilization.gpu,clocks.gr,memory.used --format=csv | Set-Content -LiteralPath "$directory\gpu_before.txt"}
    $arguments=@($projectPath,'-game','-windowed','-ForceRes','-RenderOffscreen','-ResX=1600','-ResY=900','-unattended','-nosplash','-nosound',"-frontier=$directory","-abslog=$directory\game.log")
    if($View){$arguments+="-frontierview=$View"}
    if($Legacy){$arguments+='-noquarrydress'}
    $quoted=$arguments | ForEach-Object {'"'+$_.Replace('"','\"')+'"'}
    $process=Start-Process -FilePath $editorPath -ArgumentList $quoted -WindowStyle Hidden -PassThru
    $process.WaitForExit()
    Write-Output "$Name exit=$($process.ExitCode)"
    if($process.ExitCode -ne 0){throw "$Name failed; see $directory\game.log"}
    $sceneLog=Get-Content -LiteralPath "$directory\game.log" -Raw
    if($sceneLog -match 'TRIAL FAIL:' -or $sceneLog -notmatch 'Automation finished \('){throw "$Name reported a failed or incomplete live run"}
    $shots=if($View -eq 'compare'){@('01_daylight.png','08_rock_contact.png')}elseif($View -eq 'overview'){@('00_overview.png')}else{@()}
    foreach($shot in $shots){if(-not(Test-Path -LiteralPath (Join-Path $directory $shot))){throw "$Name did not capture $shot"}}
    if(-not $View -and (Get-Content -LiteralPath "$directory\gate_report.md" -Raw) -notmatch 'ALL PASS'){throw "$Name gate report did not pass"}
}
RunQuarry 'WarmA' $true 'compare'
RunQuarry 'WarmB' $false 'compare'
foreach($pair in 1..$Pairs){RunQuarry "A$pair" $true 'compare';RunQuarry "B$pair" $false 'compare'}
if($IncludeGates){RunQuarry 'BaselineGate' $true '';RunQuarry 'Overview' $false 'overview'}
Write-Output "Comparison output: $outputPath"
Write-Output 'Check pre-launch GPU load and run stability before interpreting timings. The control uses fresh authored starts.'
