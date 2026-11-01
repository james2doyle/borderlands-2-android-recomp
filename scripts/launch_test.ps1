<#
.SYNOPSIS
  Bounded, logged, user-safe launch of a ReXGlue build (ReXGlueKit).

.DESCRIPTION
  Starts the exe with debug logging flushed every second, waits up to -Secs,
  then reports whether it is still running, exited, or crashed, and tails the
  newest log. POLICY (learned the hard way on Borderlands): never force-kill a
  launch a human may be playing. By default this script shows a visible notice
  and does NOT kill on timeout; pass -KillOnTimeout only for unattended runs
  you are sure nobody is using.

.EXAMPLE
  .\launch_test.ps1 -Exe out\build\win-amd64-relwithdebinfo\mytitle.exe -GameDir game -Secs 90
#>
param(
  [Parameter(Mandatory)] [string]$Exe,
  [Parameter(Mandatory)] [string]$GameDir,
  [int]$Secs = 90,
  [switch]$KillOnTimeout,
  [string]$GpuPlugin = 'xenos',
  [string[]]$ExtraArgs = @()
)
$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path $Exe).Path; $GameDir = (Resolve-Path $GameDir).Path
$name = [IO.Path]::GetFileNameWithoutExtension($Exe)
$running = Get-Process -Name $name -ErrorAction SilentlyContinue
if ($running) { Write-Warning "$name is already running (pid $($running.Id -join ',')). Not starting another; not killing it."; exit 2 }
$exeDir = Split-Path $Exe
$runArgs = @("--game_data_root=$GameDir", "--gpu_plugin=$GpuPlugin", '--log_level=debug', '--log_flush_interval=1') + $ExtraArgs
$t0 = Get-Date
Write-Host "[$($t0.ToString('HH:mm:ss'))] starting $name $($runArgs -join ' ')"
$p = Start-Process -FilePath $Exe -ArgumentList $runArgs -WorkingDirectory $exeDir -PassThru
if (-not $KillOnTimeout) {
  Write-Host "NOTICE: this test will NOT close the game. Close it yourself when done."
}
$exited = $p.WaitForExit($Secs * 1000)
if ($exited) { Write-Host ("exited after {0:n0}s, code 0x{1:X8}" -f ((Get-Date) - $t0).TotalSeconds, $p.ExitCode) }
elseif ($KillOnTimeout) { Write-Host "still running after ${Secs}s -> -KillOnTimeout set, stopping pid $($p.Id)"; Stop-Process -Id $p.Id -Force }
else { Write-Host "still running after ${Secs}s (pid $($p.Id)); left running on purpose." }
$log = Get-ChildItem (Join-Path $exeDir 'logs') -Filter *.log -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
if ($log) {
  Write-Host "--- $($log.FullName) ($([math]::Round($log.Length/1KB)) KB) ---"
  Select-String -Path $log.FullName -Pattern 'FATAL|unregistered function|Unhandled|exception' | Select-Object -Last 15 | ForEach-Object Line
  Get-Content $log.FullName -Tail 15
}
$dumps = Get-ChildItem (Join-Path $exeDir 'crashdumps') -Filter *.dmp -ErrorAction SilentlyContinue | Where-Object LastWriteTime -ge $t0
if ($dumps) { Write-Host "NEW CRASH DUMPS:"; $dumps | ForEach-Object { "  $($_.FullName)" } }
