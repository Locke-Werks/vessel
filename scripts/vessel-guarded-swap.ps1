<#
.SYNOPSIS
Swaps the streaming host from Apollo to Vessel and back, reverting unattended unless Vessel comes up healthy.

.DESCRIPTION
The streaming host is usually the only remote path into this machine, so a swap must never depend on the
stream, or on the session that requested it, staying up. Run the swap through Start-VesselSwap.ps1, which
launches this script as a detached SYSTEM scheduled task. The other modes are safe to run directly.

Modes:
  install  Copy a staged Vessel tree to C:\Program Files\Vessel, seed its config (settings, apps, paired
           clients, credentials) from Apollo, and register VesselService as manual start. Apollo keeps running.
  swap     Stop Apollo, start Vessel, wait for health. Kept only if healthy; otherwise Apollo is restored.
  revert   Stop Vessel, start Apollo, Apollo back to automatic start.
  commit   Make the kept swap survive reboots: Vessel automatic, Apollo manual (left installed for rollback).

Health means: Vessel's own sunshine.exe started after the swap, the config port listens, the encoder probe
found NVENC, and with -RequireStream a client is really streaming (or the keep-flag file exists). Vessel
reuses Apollo's pairing state, so an existing client such as VoidLink reconnects without re-pairing.

Must stay compatible with Windows PowerShell 5.1: SYSTEM cannot run the Store copy of pwsh.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('install', 'swap', 'revert', 'commit')]
    [string]$Mode,
    [string]$StageDir,
    [int]$HealthSeconds = 300,
    [switch]$RequireStream,
    # Forces the health check to fail, to prove the revert path without a broken build.
    [switch]$SimulateFailure,
    [string]$NetAdapter = '10GigE',
    [string]$ApolloDir = 'C:\Program Files\Apollo',
    [string]$VesselDir = 'C:\Program Files\Vessel',
    [string]$StateDir = 'C:\ProgramData\Vessel\swap'
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $StateDir | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$logFile = Join-Path $StateDir "swap-$stamp-$Mode.log"
$keepFlag = Join-Path $StateDir 'keep'
$vesselExe = Join-Path $VesselDir 'sunshine.exe'
$vesselLog = Join-Path $VesselDir 'config\sunshine.log'

function Write-Log([string]$msg) {
    $line = '{0} {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $msg
    Add-Content -Path $logFile -Value $line
    Write-Host $line
}

# Both hosts are named sunshine.exe, so processes are told apart by path.
function Get-HostProcess([string]$dir) {
    Get-CimInstance Win32_Process -Filter "Name = 'sunshine.exe'" |
        Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($dir, [StringComparison]::OrdinalIgnoreCase) }
}

function Stop-HostService([string]$service, [string]$dir) {
    Write-Log "stopping $service"
    Stop-Service $service -Force -ErrorAction SilentlyContinue
    $deadline = (Get-Date).AddSeconds(45)
    while ((Get-HostProcess $dir) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
    $left = Get-HostProcess $dir
    if ($left) {
        Write-Log "sunshine.exe under $dir still running after 45 s; terminating it"
        $left | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
        Start-Sleep -Seconds 2
    }
}

function Test-VesselHealthy([datetime]$since) {
    if ($SimulateFailure) { return 'simulated failure' }
    $p = Get-HostProcess $VesselDir | Select-Object -First 1
    if (-not $p) { return 'Vessel sunshine.exe not running' }
    if ($p.CreationDate -lt $since) { return 'Vessel sunshine.exe not restarted yet' }
    if (-not (Get-NetTCPConnection -LocalPort 47990 -State Listen -ErrorAction SilentlyContinue)) {
        return 'config port 47990 not listening'
    }
    if (-not (Test-Path $vesselLog)) { return 'no Vessel sunshine.log yet' }
    $text = Get-Content -Path $vesselLog -Raw -ErrorAction SilentlyContinue
    if ($text -notmatch 'Found (H\.264|HEVC|AV1) encoder: \w+_nvenc') { return 'encoder probe has not found NVENC yet' }
    return $null
}

function Test-StreamFlowing {
    # Windows does not count the host's UDP sends per process, so watch the LAN adapter instead:
    # 10 s above 1 MB/s with the video port owned by Vessel means a client is really streaming.
    $p = Get-HostProcess $VesselDir | Select-Object -First 1
    if (-not $p) { return $false }
    $video = Get-NetUDPEndpoint -OwningProcess $p.ProcessId -ErrorAction SilentlyContinue | Where-Object { $_.LocalPort -eq 47998 }
    if (-not $video) { return $false }
    $a = (Get-NetAdapterStatistics -Name $NetAdapter).SentBytes
    Start-Sleep -Seconds 10
    $b = (Get-NetAdapterStatistics -Name $NetAdapter).SentBytes
    return (($b - $a) / 10 / 1KB) -gt 1024
}

function Wait-Healthy([datetime]$since) {
    $deadline = $since.AddSeconds($HealthSeconds)
    $why = 'not checked'
    while ((Get-Date) -lt $deadline) {
        $why = Test-VesselHealthy $since
        if (-not $why) {
            if (-not $RequireStream) { return $true }
            if (Test-Path $keepFlag) { Write-Log 'keep-flag present'; return $true }
            if (Test-StreamFlowing) { Write-Log 'client stream is flowing'; return $true }
            $why = 'waiting for a client stream (connect, or create the keep-flag)'
        }
        Start-Sleep -Seconds 3
    }
    Write-Log "health check failed: $why"
    return $false
}

function Restore-Apollo {
    Stop-HostService 'VesselService' $VesselDir
    Set-Service ApolloService -StartupType Automatic
    Write-Log 'starting ApolloService'
    Start-Service ApolloService
}

Remove-Item $keepFlag -ErrorAction SilentlyContinue
Write-Log "mode=$Mode stage=$StageDir requireStream=$RequireStream simulateFailure=$SimulateFailure health=${HealthSeconds}s"

switch ($Mode) {
    'install' {
        if (-not $StageDir -or -not (Test-Path (Join-Path $StageDir 'sunshine.exe'))) { throw "-StageDir has no sunshine.exe: $StageDir" }
        if (Get-HostProcess $VesselDir) { throw 'Vessel is running; revert before reinstalling' }
        New-Item -ItemType Directory -Force $VesselDir | Out-Null
        # /XD config: a reinstall replaces binaries and assets but never the live config.
        robocopy $StageDir $VesselDir /E /XD config /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)" }
        Write-Log "copied $StageDir to $VesselDir"
        $vconf = Join-Path $VesselDir 'config'
        if (-not (Test-Path $vconf)) {
            New-Item -ItemType Directory -Force $vconf | Out-Null
            foreach ($item in 'sunshine.conf', 'apps.json', 'sunshine_state.json', 'credentials') {
                $src = Join-Path $ApolloDir "config\$item"
                if (Test-Path $src) { Copy-Item $src $vconf -Recurse -Force; Write-Log "seeded config\$item from Apollo" }
            }
            # Vessel defaults to base port 48989 so a dev build can coexist with Apollo. Taking over from
            # Apollo means taking its ports too, or existing clients knock on the wrong door.
            $vconfFile = Join-Path $vconf 'sunshine.conf'
            if (-not (Select-String -Path $vconfFile -Pattern '^\s*port\s*=' -Quiet -ErrorAction SilentlyContinue)) {
                Add-Content -Path $vconfFile -Value 'port = 47989'
                Write-Log 'pinned port = 47989 in the Vessel config'
            }
        } else {
            Write-Log 'Vessel config exists; left untouched'
        }
        if (-not (Get-Service VesselService -ErrorAction SilentlyContinue)) {
            $bin = '"' + (Join-Path $VesselDir 'tools\sunshinesvc.exe') + '"'
            New-Service -Name VesselService -DisplayName 'Vessel Service' -BinaryPathName $bin -StartupType Manual | Out-Null
            Write-Log 'registered VesselService (manual start)'
        }
        Write-Log 'RESULT: INSTALLED'
    }
    'swap' {
        if (-not (Test-Path $vesselExe)) { throw 'Vessel is not installed; run -Mode install first' }
        Stop-HostService 'ApolloService' $ApolloDir
        $since = Get-Date
        Write-Log 'starting VesselService'
        Start-Service VesselService
        if (Wait-Healthy $since) {
            Write-Log 'RESULT: KEPT (Apollo stays installed; run -Mode commit to keep it across reboots)'
        } else {
            Restore-Apollo
            Write-Log 'RESULT: REVERTED'
        }
    }
    'revert' {
        Restore-Apollo
        Write-Log 'RESULT: REVERTED'
    }
    'commit' {
        if (-not (Get-HostProcess $VesselDir)) { throw 'Vessel is not the running host; swap first' }
        Set-Service VesselService -StartupType Automatic
        Set-Service ApolloService -StartupType Manual
        Write-Log 'VesselService automatic, ApolloService manual'
        Write-Log 'RESULT: COMMITTED'
    }
}
