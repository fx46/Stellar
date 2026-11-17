# Shared helpers for building, testing and running Stellar from scripts.
#
#   Import-Module (Join-Path $PSScriptRoot 'StellarRun.psm1') -Force
#   Initialize-StellarRun                      # or -Engine <UE root>\Engine
#   Invoke-StellarBuild -Target StellarEditor -Log <file>
#   $tests = Invoke-StellarTests -Out <dir>
#   $run = Invoke-StellarGame -Name gate -Out <dir> -Flag gate
#   $check = Test-StellarRun $run -Report 'report.md' -Screenshots 'gate_0_mining'
#
# Every launch has a timeout and is killed (with its child processes) when it runs over.
# Only processes started here are ever stopped. Windows PowerShell 5.1 compatible.

$script:Engine = 'C:\Program Files\Epic Games\UE_5.8\Engine'
$script:ProjectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$script:Project = Join-Path $script:ProjectRoot 'Stellar.uproject'

function Initialize-StellarRun {
    param([string]$Engine = '', [string]$ProjectRoot = '')
    if ($Engine) { $script:Engine = $Engine }
    if ($ProjectRoot) {
        $script:ProjectRoot = [IO.Path]::GetFullPath($ProjectRoot)
        $script:Project = Join-Path $script:ProjectRoot 'Stellar.uproject'
    }
    foreach ($path in @($script:Project, (Join-Path $script:Engine 'Binaries\Win64\UnrealEditor.exe'))) {
        if (-not (Test-Path -LiteralPath $path)) { throw "Not found: $path" }
    }
    [pscustomobject]@{ Engine = $script:Engine; ProjectRoot = $script:ProjectRoot; Project = $script:Project }
}

function Get-StellarPaths {
    [pscustomobject]@{
        Engine      = $script:Engine
        ProjectRoot = $script:ProjectRoot
        Project     = $script:Project
        Editor      = Join-Path $script:Engine 'Binaries\Win64\UnrealEditor.exe'
        EditorCmd   = Join-Path $script:Engine 'Binaries\Win64\UnrealEditor-Cmd.exe'
        BuildBat    = Join-Path $script:Engine 'Build\BatchFiles\Build.bat'
    }
}

function New-StellarFolder([string]$Path) {
    $full = [IO.Path]::GetFullPath($Path)
    New-Item -ItemType Directory -Force -Path $full | Out-Null
    $full
}

function Read-StellarText([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return '' }
    # Unreal may still hold the log open for writing; share it.
    $stream = [IO.File]::Open($Path, 'Open', 'Read', 'ReadWrite')
    try { (New-Object IO.StreamReader($stream)).ReadToEnd() } finally { $stream.Dispose() }
}

function Stop-StellarTree([int]$ProcessId) {
    # taskkill /T stops the launched process and its children (shader workers), nothing else.
    & taskkill.exe /PID $ProcessId /T /F 2>&1 | Out-Null
}

function Start-StellarProcess {
    <#
    Starts a process, waits up to TimeoutSeconds, kills its tree on timeout.
    Returns ExitCode, TimedOut and Seconds.
    #>
    param(
        [Parameter(Mandatory)][string]$FilePath,
        [string[]]$Arguments = @(),
        [int]$TimeoutSeconds = 600,
        [string]$StdOut = '',
        [switch]$Visible
    )
    $quoted = $Arguments | ForEach-Object { if ($_ -match '[\s"]') { '"' + $_.Replace('"', '\"') + '"' } else { $_ } }
    $start = @{ FilePath = $FilePath; PassThru = $true }
    if ($quoted) { $start.ArgumentList = $quoted }
    if ($StdOut) {
        $start.RedirectStandardOutput = $StdOut
        $start.RedirectStandardError = "$StdOut.err"
        $start.NoNewWindow = $true
    } elseif (-not $Visible) {
        $start.WindowStyle = 'Hidden'
    }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $process = Start-Process @start
    $null = $process.Handle # Keeps the exit code readable in Windows PowerShell 5.1.
    $timedOut = -not $process.WaitForExit($TimeoutSeconds * 1000)
    if ($timedOut) {
        Stop-StellarTree $process.Id
        $null = $process.WaitForExit(30000)
    }
    $clock.Stop()
    $code = $null
    try { $code = $process.ExitCode } catch { }
    [pscustomobject]@{ ExitCode = $code; TimedOut = $timedOut; Seconds = [math]::Round($clock.Elapsed.TotalSeconds, 1); Id = $process.Id }
}

function Get-HeavyProcesses {
    <#
    Lists processes that distort timings: other Unreal instances, builds (dotnet, cl, link) and
    javaw. Reports only; never stops anything. -Except skips process IDs started by the caller.
    #>
    param([int[]]$Except = @())
    $names = 'UnrealEditor', 'UnrealEditor-Cmd', 'ShaderCompileWorker', 'dotnet', 'cl', 'link', 'javaw'
    $found = @(Get-Process -Name $names -ErrorAction SilentlyContinue | Where-Object { $Except -notcontains $_.Id })
    $found | Group-Object ProcessName | ForEach-Object { [pscustomobject]@{ Name = $_.Name; Count = $_.Count } }
}

function Format-HeavyProcesses($List) {
    $items = @($List)
    if ($items.Count -eq 0) { return 'none' }
    ($items | ForEach-Object { "$($_.Name) x$($_.Count)" }) -join ', '
}

function Invoke-StellarBuild {
    <#
    Builds one target (StellarEditor or Stellar) with Build.bat. Retries when another worktree
    holds a DLL or the build fails for a transient file lock.
    #>
    param(
        [ValidateSet('StellarEditor', 'Stellar')][string]$Target = 'StellarEditor',
        [Parameter(Mandatory)][string]$Log,
        [int]$TimeoutSeconds = 1800,
        [int]$Retries = 3
    )
    $paths = Get-StellarPaths
    $arguments = @($Target, 'Win64', 'Development', "-Project=$($paths.Project)", '-WaitMutex', '-NoHotReloadFromIDE')
    $total = 0.0
    for ($attempt = 1; $attempt -le $Retries; $attempt++) {
        $attemptLog = if ($attempt -eq 1) { $Log } else { "$Log.$attempt" }
        $result = Start-StellarProcess -FilePath $paths.BuildBat -Arguments $arguments -TimeoutSeconds $TimeoutSeconds -StdOut $attemptLog
        $total += $result.Seconds
        $text = (Read-StellarText $attemptLog) + (Read-StellarText "$attemptLog.err")
        $ok = -not $result.TimedOut -and $result.ExitCode -eq 0 -and $text -match 'Result: Succeeded'
        if ($ok) {
            return [pscustomobject]@{ Ok = $true; Seconds = $total; Detail = "$Target built" + $(if ($attempt -gt 1) { " (attempt $attempt)" } else { '' }); Log = $attemptLog }
        }
        $transient = $text -match 'LNK1104|being used by another process|cannot access the file|Unable to delete|Failed to delete|ConflictingInstance|another instance'
        if ($result.TimedOut -or -not $transient -or $attempt -eq $Retries) {
            $why = if ($result.TimedOut) { "timed out after $TimeoutSeconds s" } else { "exit $($result.ExitCode)" }
            $firstError = ($text -split "`r?`n" | Where-Object { $_ -match 'error' } | Select-Object -First 1)
            return [pscustomobject]@{ Ok = $false; Seconds = $total; Detail = "$Target $why; $firstError".Trim(); Log = $attemptLog; TimedOut = $result.TimedOut }
        }
        Start-Sleep -Seconds 20
    }
}

function Get-StellarTestResults([string]$Log) {
    $text = Read-StellarText $Log
    $lines = $text -split "`r?`n" | Where-Object { $_ -match 'Test Completed\. Result=\{' }
    $passed = @($lines | Where-Object { $_ -match 'Result=\{Success\}' }).Count
    $failedLines = @($lines | Where-Object { $_ -notmatch 'Result=\{Success\}' })
    $performed = if ($text -match 'Automation Test Queue Empty (\d+) tests performed') { [int]$Matches[1] } else { -1 }
    $names = $failedLines | ForEach-Object { if ($_ -match 'Name=\{([^}]*)\}') { $Matches[1] } else { $_.Trim() } }
    [pscustomobject]@{ Performed = $performed; Passed = $passed; Failed = $failedLines.Count; FailedNames = @($names) }
}

function Invoke-StellarTests {
    <#
    Runs automation tests headless (-nullrhi). Passes when the queue finished, every completed test
    succeeded and as many tests completed as were performed. Unreal can exit 0 despite failures,
    so the log decides.
    #>
    param(
        [Parameter(Mandatory)][string]$Out,
        [string]$Filter = 'Stellar',
        [string[]]$Extra = @(),
        [int]$TimeoutSeconds = 900,
        [int]$Expected = 0
    )
    $paths = Get-StellarPaths
    $dir = New-StellarFolder $Out
    $log = Join-Path $dir 'tests.log'
    $arguments = @($paths.Project, "-ExecCmds=Automation RunTests $Filter", '-TestExit=Automation Test Queue Empty',
        '-unattended', '-nosplash', '-nullrhi', '-nosound', "-abslog=$log") + $Extra
    $run = Start-StellarProcess -FilePath $paths.EditorCmd -Arguments $arguments -TimeoutSeconds $TimeoutSeconds -StdOut (Join-Path $dir 'tests-console.log')
    $r = Get-StellarTestResults $log
    $problems = @()
    if ($run.TimedOut) { $problems += "timed out after $TimeoutSeconds s" }
    elseif ($run.ExitCode -ne 0) { $problems += "exit $($run.ExitCode)" }
    if ($r.Performed -lt 1) { $problems += 'queue did not finish' }
    if ($r.Failed -gt 0) { $problems += "failed: $(($r.FailedNames | Select-Object -First 5) -join ', ')" }
    if ($r.Performed -ge 1 -and $r.Passed -ne $r.Performed) { $problems += "$($r.Passed) of $($r.Performed) succeeded" }
    if ($Expected -gt 0 -and $r.Performed -ne $Expected) { $problems += "expected $Expected tests, ran $($r.Performed)" }
    $detail = "$($r.Passed)/$([math]::Max($r.Performed, 0)) tests"
    if ($problems) { $detail += '; ' + ($problems -join '; ') }
    [pscustomobject]@{ Ok = ($problems.Count -eq 0); Seconds = $run.Seconds; Detail = $detail; Log = $log; TimedOut = $run.TimedOut; Results = $r }
}

function Invoke-StellarGame {
    <#
    Launches the game (UnrealEditor.exe -game) with one automation flag, e.g. -Flag gate gives
    -gate=<Out>. The run writes into Out, logs to Out\game.log, and is killed after TimeoutSeconds.
    -Offscreen renders without a visible window (screenshots still work); -NullRhi skips rendering.
    #>
    param(
        [Parameter(Mandatory)][string]$Out,
        [string]$Flag = '',
        [string[]]$Extra = @(),
        [int]$Width = 1600,
        [int]$Height = 900,
        [int]$TimeoutSeconds = 300,
        [switch]$Offscreen,
        [switch]$NullRhi,
        [switch]$Sound
    )
    $paths = Get-StellarPaths
    $dir = New-StellarFolder $Out
    $log = Join-Path $dir 'game.log'
    if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log -Force }
    $arguments = @($paths.Project, '-game', '-windowed', "-ResX=$Width", "-ResY=$Height", '-unattended', '-nosplash')
    if ($Offscreen) { $arguments += @('-ForceRes', '-RenderOffscreen') }
    if ($NullRhi) { $arguments += '-nullrhi' }
    if (-not $Sound) { $arguments += '-nosound' }
    if ($Flag) { $arguments += "-$Flag=$dir" }
    $arguments += "-abslog=$log"
    $arguments += $Extra
    $run = Start-StellarProcess -FilePath $paths.Editor -Arguments $arguments -TimeoutSeconds $TimeoutSeconds -Visible:(-not $Offscreen)
    [pscustomobject]@{ Dir = $dir; Log = $log; ExitCode = $run.ExitCode; TimedOut = $run.TimedOut; Seconds = $run.Seconds; Timeout = $TimeoutSeconds; Id = $run.Id }
}

function Test-StellarRun {
    <#
    Judges a game run from its log and output folder:
    - exit code 0 and no timeout;
    - 'Automation finished (' reached (unless -NoFinishMarker);
    - no 'TRIAL FAIL:' line, no 'Failed to compile Material', no 'Result={Fail';
    - at least one 'TRIAL PASS:' when -RequireChecks;
    - Report (a file in the folder) contains ReportPattern (default 'ALL PASS');
    - every name in Screenshots exists as <name>.png in the folder.
    #>
    param(
        [Parameter(Mandatory)]$Run,
        [string]$Report = '',
        [string]$ReportPattern = 'ALL PASS',
        [string[]]$Screenshots = @(),
        [switch]$RequireChecks,
        [switch]$NoFinishMarker
    )
    $text = Read-StellarText $Run.Log
    $problems = @()
    if ($Run.TimedOut) { $problems += "timed out after $($Run.Timeout) s" }
    elseif ($Run.ExitCode -ne 0) { $problems += "exit $($Run.ExitCode)" }
    if (-not $text) { $problems += 'no log' }
    $lines = $text -split "`r?`n"
    $passes = @($lines | Where-Object { $_ -match 'TRIAL PASS: ' }).Count
    $fails = @($lines | Where-Object { $_ -match 'TRIAL FAIL: ' } | ForEach-Object { ($_ -split 'TRIAL FAIL: ', 2)[1].Trim() })
    if ($fails.Count) { $problems += "$($fails.Count) check(s) failed: $(($fails | Select-Object -First 3) -join ' | ')" }
    if ($RequireChecks -and $passes -eq 0) { $problems += 'no TRIAL PASS lines' }
    if (-not $NoFinishMarker -and $text -and $text -notmatch 'Automation finished \(') { $problems += 'did not finish' }
    if ($text -match 'Failed to compile Material') { $problems += 'material compile failure' }
    if ($text -match 'Result=\{Fail') { $problems += 'test failure in log' }
    if ($Report) {
        $reportPath = Join-Path $Run.Dir $Report
        $reportText = Read-StellarText $reportPath
        if (-not $reportText) { $problems += "no $Report" }
        elseif ($reportText -notmatch $ReportPattern) { $problems += "$Report lacks '$ReportPattern'" }
    }
    $missing = @($Screenshots | Where-Object { -not (Test-Path -LiteralPath (Join-Path $Run.Dir "$_.png")) })
    if ($missing.Count) { $problems += "missing screenshots: $($missing -join ', ')" }
    $detail = "$passes checks"
    if ($Screenshots.Count) { $detail += ", $($Screenshots.Count - $missing.Count)/$($Screenshots.Count) shots" }
    $detail += ", $($Run.Seconds) s"
    if ($problems) { $detail += '; ' + ($problems -join '; ') }
    [pscustomobject]@{ Ok = ($problems.Count -eq 0); Seconds = $Run.Seconds; Detail = $detail; Log = $Run.Log; Passes = $passes; Fails = $fails; TimedOut = $Run.TimedOut }
}

function Invoke-StellarPython {
    <# Runs one of the Scripts\build_*.py asset generators through the editor's Python commandlet. #>
    param(
        [Parameter(Mandatory)][string]$Script,
        [Parameter(Mandatory)][string]$Out,
        [int]$TimeoutSeconds = 1200
    )
    $paths = Get-StellarPaths
    $dir = New-StellarFolder $Out
    $scriptPath = if ([IO.Path]::IsPathRooted($Script)) { $Script } else { Join-Path $paths.ProjectRoot "Scripts\$Script" }
    $log = Join-Path $dir (([IO.Path]::GetFileNameWithoutExtension($scriptPath)) + '.log')
    $arguments = @($paths.Project, '-run=pythonscript', "-script=$scriptPath", '-unattended', '-nosplash', '-nullrhi', "-abslog=$log")
    $run = Start-StellarProcess -FilePath $paths.EditorCmd -Arguments $arguments -TimeoutSeconds $TimeoutSeconds -StdOut "$log.console"
    $text = Read-StellarText $log
    $problems = @()
    if ($run.TimedOut) { $problems += "timed out after $TimeoutSeconds s" } elseif ($run.ExitCode -ne 0) { $problems += "exit $($run.ExitCode)" }
    if ($text -match 'Traceback \(most recent call last\)') { $problems += 'Python traceback' }
    $detail = "$(Split-Path -Leaf $scriptPath), $($run.Seconds) s"
    if ($problems) { $detail += '; ' + ($problems -join '; ') }
    [pscustomobject]@{ Ok = ($problems.Count -eq 0); Seconds = $run.Seconds; Detail = $detail; Log = $log; TimedOut = $run.TimedOut }
}

function Wait-GpuIdle {
    <#
    For timing runs: waits until nvidia-smi reports GPU utilization <= MaxPercent on Streak
    consecutive readings (half a second apart), saving the samples to SampleFile. Throws when the
    GPU stays busy or the sensor is missing.
    #>
    param([string]$SampleFile = '', [int]$MaxPercent = 5, [int]$Streak = 3, [int]$Attempts = 20)
    $smi = Get-Command nvidia-smi.exe -ErrorAction SilentlyContinue
    if (-not $smi) { throw 'nvidia-smi not found; cannot check GPU load' }
    $run = 0; $samples = @()
    for ($i = 0; $i -lt $Attempts; $i++) {
        $reading = & $smi.Source --query-gpu=utilization.gpu --format=csv,noheader,nounits
        if ($LASTEXITCODE -ne 0) { throw 'Cannot read GPU utilization' }
        $percent = [int]($reading | Select-Object -First 1); $samples += $percent
        if ($percent -le $MaxPercent) { $run++ } else { $run = 0 }
        if ($run -ge $Streak) { break }
        Start-Sleep -Milliseconds 500
    }
    if ($SampleFile) { $samples | Set-Content -LiteralPath $SampleFile }
    if ($run -lt $Streak) { throw "GPU busy: need $Streak consecutive readings <= $MaxPercent% (got $($samples -join ' '))" }
    $samples
}

function Format-StellarSummary {
    <# Renders stage results (Stage, Result, Seconds, Detail) as a Markdown table. #>
    param([Parameter(Mandatory)]$Results)
    $rows = @('| Stage | Result | Seconds | Detail |', '|---|---|---:|---|')
    foreach ($r in $Results) { $rows += "| $($r.Stage) | $($r.Result) | $($r.Seconds) | $(($r.Detail -replace '\|', '/')) |" }
    $rows -join "`n"
}

Export-ModuleMember -Function Initialize-StellarRun, Get-StellarPaths, New-StellarFolder, Read-StellarText, Start-StellarProcess,
    Get-HeavyProcesses, Format-HeavyProcesses, Invoke-StellarBuild, Get-StellarTestResults, Invoke-StellarTests, Invoke-StellarGame,
    Test-StellarRun, Invoke-StellarPython, Wait-GpuIdle, Format-StellarSummary
