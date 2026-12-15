<#
.SYNOPSIS
Runs vessel-guarded-swap.ps1 as a detached SYSTEM scheduled task and returns immediately.

.DESCRIPTION
Swapping hosts drops the stream that may be the only view of this machine, so the swap and its automatic
revert run under SYSTEM, independent of the caller's session. Progress lands in
C:\ProgramData\Vessel\swap\swap-<timestamp>-<mode>.log; the last line is "RESULT: KEPT" or "RESULT: REVERTED".
#>
[CmdletBinding()]
param(
    [ValidateSet('swap', 'revert')]
    [string]$Mode = 'swap',
    [int]$HealthSeconds = 300,
    [switch]$RequireStream,
    [switch]$SimulateFailure
)

$ErrorActionPreference = 'Stop'
$guard = Join-Path $PSScriptRoot 'vessel-guarded-swap.ps1'
$parts = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + $guard + '"'), '-Mode', $Mode,
    '-HealthSeconds', $HealthSeconds)
if ($RequireStream) { $parts += '-RequireStream' }
if ($SimulateFailure) { $parts += '-SimulateFailure' }

$taskName = 'vessel-guarded-swap'
$ps51 = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$action = New-ScheduledTaskAction -Execute $ps51 -Argument ($parts -join ' ')
$principal = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
$settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit (New-TimeSpan -Minutes 30) `
    -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -MultipleInstances IgnoreNew
Register-ScheduledTask -TaskName $taskName -Action $action -Principal $principal -Settings $settings -Force | Out-Null
Start-ScheduledTask -TaskName $taskName
Write-Host "started task '$taskName': $($parts -join ' ')"
