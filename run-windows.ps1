# Launch kyty_emulator.exe on Windows with Saros / Unreal Engine / DLSS / Streamline options.
# Examples:
#   .\run-windows.ps1 -Game D:\Games\Saros
#   .\run-windows.ps1 -Game D:\Games\Saros -Dlss performance -FrameGen 1
#   .\run-windows.ps1 -Game D:\Games\Saros -RenderScale 75 -UnrealCvar r.ScreenPercentage=75
#   .\run-windows.ps1 -Game D:\Games\Saros -Set KYTY_FLIP_WHEN_DONE=1,KYTY_HOT_PROBE=5 -DryRun
param(
	[string]$Game = '',
	[string]$Exe = $(if (Test-Path "$PSScriptRoot\kyty_emulator.exe") { "$PSScriptRoot\kyty_emulator.exe" } else { "$PSScriptRoot\_Build\windows\kyty_emulator.exe" }),
	[string]$DataDir = '',
	[int]$Width = 0,
	[int]$Height = 0,
	[switch]$Fullscreen,
	[switch]$Stretch,
	[switch]$Hdr,
	[ValidateSet('', 'Fifo', 'Mailbox', 'Immediate')][string]$PresentMode = '',
	[int]$Language = -1,
	[int]$Gpu = -1,
	[switch]$PerfOverlay,
	[switch]$NoSound,
	[switch]$SkipNotice,
	[switch]$Pro,
	[ValidateSet('', 'on', 'off')][string]$OcclusionQueries = '',
	[switch]$Precompile,
	[switch]$NoBootPrecompile,
	[ValidateSet('', 'off', 'auto', 'quality', 'balanced', 'performance', 'ultra')][string]$Dlss = '',
	[string]$DlssFolder = '',
	[int]$FrameGen = -1,
	[string]$StreamlineDir = '',
	[int]$RenderScale = 0,
	[string[]]$UnrealCvar = @(),
	[ValidateSet('file', 'console', 'off')][string]$Log = 'file',
	[string[]]$Set = @(),
	[string]$ExtraArgs = '',
	[switch]$Follow,
	[switch]$DryRun
)

$ErrorActionPreference = 'Stop'

if (!(Test-Path -LiteralPath $Exe)) {
	if (!$DryRun) { throw "Missing $Exe" }
	Write-Host "warning: missing $Exe"
}

function Test-Game([string]$path) {
	$path -and ((Test-Path -LiteralPath "$path\eboot.bin") -or (Test-Path -LiteralPath $path -PathType Leaf))
}

function Format-Argument([string]$text) {
	if ($text -and $text -notmatch '[\s"]') { return $text }
	return '"' + ($text -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"'
}

$gameFile = "$PSScriptRoot\game-path.txt"
$remember = [bool]$Game
if (!$Game -and (Test-Path -LiteralPath $gameFile)) {
	$Game = "$(Get-Content -LiteralPath $gameFile -Raw)".Trim()
}
if (!(Test-Game $Game)) {
	$problem = if ($Game) { "No game found at '$Game' (expected a folder with eboot.bin or a .zar/.elf file)" } else { 'No game given (-Game <folder|eboot.bin|file.zar>)' }
	if (!$DryRun) { throw $problem }
	Write-Host "warning: $problem"
}
if ($remember -and !$DryRun) {
	Set-Content -LiteralPath $gameFile $Game -Encoding UTF8
}

if (!$DataDir) { $DataDir = $PSScriptRoot }
$DataDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($DataDir)
if ($DataDir.Length -gt 3) { $DataDir = $DataDir.TrimEnd('\') }

$options = New-Object System.Collections.Generic.List[string]
function Add-Opt([string]$name, [string]$value) {
	$options.Add($name)
	$options.Add($value)
}

if ($Width -gt 0) { Add-Opt '--screen-width' "$Width" }
if ($Height -gt 0) { Add-Opt '--screen-height' "$Height" }
if ($Fullscreen -and !$Precompile) { $options.Add('--fullscreen') }
if ($Stretch) { $options.Add('--stretch') }
if ($Hdr) { $options.Add('--hdr') }
if ($PresentMode) { Add-Opt '--present-mode' $PresentMode }
if ($Language -ge 0) { Add-Opt '--console-language' "$Language" }
if ($Gpu -ge 0) { Add-Opt '--gpu' "$Gpu" }
if ($PerfOverlay) { $options.Add('--perf-overlay') }
if ($NoSound) { $options.Add('--no-sound') }
if ($SkipNotice) { $options.Add('--skip-notice-screen') }
if ($Pro) { $options.Add('--trinity') }
if ($OcclusionQueries -eq 'off') { $options.Add('--no-occlusion-queries') }
if ($Precompile) { $options.Add('--precompile-only') }
if ($NoBootPrecompile) { $options.Add('--no-boot-precompile') }

$usingFixedDlssScale = $false
if ($Dlss -and $Dlss -ne 'off') {
	Add-Opt '--upscaler' 'DLSS'
	if ($DlssFolder) { Add-Opt '--dlss-folder' $DlssFolder }
	$percents = @{ ultra = '33.3333'; performance = '50'; balanced = '58'; quality = '66.6667' }
	if ($percents.ContainsKey($Dlss)) {
		Add-Opt '--upscaler-render-percent' $percents[$Dlss]
		$usingFixedDlssScale = $true
	}
}

if ($RenderScale -gt 0 -and !$usingFixedDlssScale) {
	if ($RenderScale -lt 10 -or $RenderScale -gt 200) {
		throw '-RenderScale must be between 10 and 200'
	}
	if ($RenderScale -ne 100) {
		Add-Opt '--unreal-render-scale' "$RenderScale"
	}
}

foreach ($raw in $UnrealCvar) {
	foreach ($pair in ($raw -split ',')) {
		$trimmed = $pair.Trim()
		if (!$trimmed) { continue }
		if ($trimmed -notmatch '^[A-Za-z][A-Za-z0-9_.]*=[x*]?-?[0-9.]+$') {
			throw "-UnrealCvar takes name=number or name=x<factor>, got '$trimmed'"
		}
		Add-Opt '--unreal-cvar' $trimmed
	}
}

$logDir = Join-Path $DataDir 'logs'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
if ($Log -eq 'file') {
	if (!$DryRun) { New-Item -ItemType Directory -Force -Path $logDir | Out-Null }
	Add-Opt '--printf-direction' 'File'
	Add-Opt '--printf-output-file' (Join-Path $logDir "$stamp.log")
} elseif ($Log -eq 'console') {
	Add-Opt '--printf-direction' 'Console'
} else {
	Add-Opt '--printf-direction' 'Silent'
}

if ($Game) { Add-Opt '--game' $Game }

if ($ExtraArgs) {
	foreach ($token in ($ExtraArgs -split '\s+' | Where-Object { $_ })) {
		$options.Add($token)
	}
}

$envChanges = @{}
if ($FrameGen -eq 0) {
	$envChanges['KYTY_FRAMEGEN'] = $null
} elseif ($FrameGen -gt 0) {
	$envChanges['KYTY_FRAMEGEN'] = "$FrameGen"
}
if ($StreamlineDir) {
	$envChanges['KYTY_STREAMLINE_DIR'] = $StreamlineDir
}
foreach ($raw in $Set) {
	foreach ($pair in ($raw -split ',')) {
		if (!$pair) { continue }
		$eq = $pair.IndexOf('=')
		if ($eq -le 0) { throw "-Set expects KEY=VALUE (or KEY= to unset), got '$pair'" }
		$k = $pair.Substring(0, $eq).Trim()
		$v = $pair.Substring($eq + 1)
		$envChanges[$k] = if ($v.Length -gt 0) { $v } else { $null }
	}
}

$argLine = ($options | ForEach-Object { Format-Argument $_ }) -join ' '

if ($DryRun) {
	Write-Host "WorkingDir: $DataDir"
	foreach ($k in ($envChanges.Keys | Sort-Object)) {
		$v = $envChanges[$k]
		if ($null -eq $v) { Write-Host "Env unset:  $k" } else { Write-Host "Env set:    $k=$v" }
	}
	Write-Host "Command:    $(Format-Argument $Exe) $argLine"
	exit 0
}

$savedEnv = @{}
foreach ($k in $envChanges.Keys) {
	$savedEnv[$k] = [Environment]::GetEnvironmentVariable($k, 'Process')
	[Environment]::SetEnvironmentVariable($k, $envChanges[$k], 'Process')
}

try {
	$psi = New-Object System.Diagnostics.ProcessStartInfo
	$psi.FileName = $Exe
	$psi.Arguments = $argLine
	$psi.WorkingDirectory = $DataDir
	$psi.UseShellExecute = $false
	$proc = [System.Diagnostics.Process]::Start($psi)
	if ($Follow) {
		$proc.WaitForExit()
		exit $proc.ExitCode
	}
} finally {
	foreach ($k in $savedEnv.Keys) {
		[Environment]::SetEnvironmentVariable($k, $savedEnv[$k], 'Process')
	}
}
