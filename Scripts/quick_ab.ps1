# Compare two builds' frame times with alternating quick benchmarks (-quickbench, about 45 s a run).
#
#   .\Scripts\quick_ab.ps1 -A <path\to\other\Stellar.uproject> -B .\Stellar.uproject -Out Saved\QuickAB\mytest
#
# A and B are two checkouts (e.g. a git worktree of an older commit, built). Runs alternate A1 B1 A2 B2 ...
# so drift in machine state hits both sides; close GPU-heavy applications first. Extra command-line
# arguments per side go in -ExtraA / -ExtraB, separated by '|' (e.g. '-noraytracing').
# Summarised per phase (site at rest, travel while streaming, far at rest) by quick_summary.py.
param(
	[Parameter(Mandatory)][string]$A,
	[Parameter(Mandatory)][string]$B,
	[Parameter(Mandatory)][string]$Out,
	[int]$Pairs = 3,
	[string]$ExtraA = '',
	[string]$ExtraB = '',
	[string]$Editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
)
$Out = [IO.Path]::GetFullPath($Out)
function Others { @(Get-Process UnrealEditor*, dotnet, cl, link, javaw -ErrorAction SilentlyContinue) }
function Run($Name, $Project, $Extra) {
	$Dir = Join-Path $Out $Name
	New-Item -ItemType Directory -Force $Dir | Out-Null
	$Clean = (Others).Count -eq 0
	$Args = @($Project, '-game', '-windowed', '-ResX=1600', '-ResY=900', '-unattended', '-nosplash', '-nosound',
		"-quickbench=$Dir", "-abslog=$Dir\game.log") + ($Extra -split '\|' | Where-Object { $_ })
	$P = Start-Process -FilePath $Editor -ArgumentList $Args -PassThru
	if (-not $P.WaitForExit(180000)) { Stop-Process -Id $P.Id -Force; "$Name TIMEOUT"; return }
	"$Name clean_start=$Clean"
}
foreach ($I in 1..$Pairs) { Run "A$I" $A $ExtraA; Run "B$I" $B $ExtraB }
python -I (Join-Path $PSScriptRoot 'quick_summary.py') $Out
