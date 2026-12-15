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

Health means: Vessel's own vessel.exe started after the swap, the config port listens, the encoder probe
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
    [string]$StateDir = 'C:\ProgramData\Vessel\swap',
    # Where vessel.exe keeps config and state. Builds before it moved there used <VesselDir>\config,
    # which vessel.exe copies over itself on first start.
    [string]$ConfigDir = 'C:\ProgramData\Vessel\config'
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $StateDir | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$logFile = Join-Path $StateDir "swap-$stamp-$Mode.log"
$keepFlag = Join-Path $StateDir 'keep'
$vesselExe = Join-Path $VesselDir 'vessel.exe'
$vesselLog = Join-Path $ConfigDir 'vessel.log'

function Write-Log([string]$msg) {
    $line = '{0} {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $msg
    Add-Content -Path $logFile -Value $line
    Write-Host $line
}

# Apollo runs sunshine.exe and Vessel runs vessel.exe, but a Vessel install from before the rename also ran
# sunshine.exe, so both names are matched and processes are told apart by path.
function Get-HostProcess([string]$dir) {
    Get-CimInstance Win32_Process -Filter "Name = 'sunshine.exe' OR Name = 'vessel.exe'" |
        Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($dir, [StringComparison]::OrdinalIgnoreCase) }
}

function Stop-HostService([string]$service, [string]$dir) {
    Write-Log "stopping $service"
    Stop-Service $service -Force -ErrorAction SilentlyContinue
    $deadline = (Get-Date).AddSeconds(45)
    while ((Get-HostProcess $dir) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
    $left = Get-HostProcess $dir
    if ($left) {
        Write-Log "host process under $dir still running after 45 s; terminating it"
        $left | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
        Start-Sleep -Seconds 2
    }
}

function Test-VesselHealthy([datetime]$since) {
    if ($SimulateFailure) { return 'simulated failure' }
    $p = Get-HostProcess $VesselDir | Select-Object -First 1
    if (-not $p) { return 'vessel.exe not running' }
    if ($p.CreationDate -lt $since) { return 'vessel.exe not restarted yet' }
    if (-not (Get-NetTCPConnection -LocalPort 47990 -State Listen -ErrorAction SilentlyContinue)) {
        return 'config port 47990 not listening'
    }
    if (-not (Test-Path $vesselLog)) { return 'no vessel.log yet' }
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
        if (-not $StageDir -or -not (Test-Path (Join-Path $StageDir 'vessel.exe'))) { throw "-StageDir has no vessel.exe: $StageDir" }
        if (Get-HostProcess $VesselDir) { throw 'Vessel is running; revert before reinstalling' }
        New-Item -ItemType Directory -Force $VesselDir | Out-Null
        # /XD config: a reinstall replaces binaries and assets but never the live config.
        robocopy $StageDir $VesselDir /E /XD config /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)" }
        Write-Log "copied $StageDir to $VesselDir"
        # Binaries from before the rename; nothing launches them once the service points at vessel-svc.exe.
        foreach ($old in 'sunshine.exe', 'tools\sunshinesvc.exe') {
            $oldPath = Join-Path $VesselDir $old
            if (Test-Path $oldPath) { Remove-Item $oldPath -Force; Write-Log "removed stale $old" }
        }
        $vconf = $ConfigDir
        $legacyConf = Join-Path $VesselDir 'config'
        if (Test-Path (Join-Path $vconf 'vessel.conf')) {
            Write-Log "Vessel config exists in $vconf; left untouched"
        } elseif (Test-Path $legacyConf) {
            # vessel.exe copies <VesselDir>\config over on first start and leaves the original for a revert.
            Write-Log "Vessel config found at $legacyConf; vessel.exe copies it to $vconf on first start"
        } else {
            New-Item -ItemType Directory -Force $vconf | Out-Null
            # ProgramData lets every user create files in subfolders; match what Program Files gave the
            # old location instead: Administrators and SYSTEM full, Users read.
            & icacls.exe $vconf /inheritance:r /grant:r '*S-1-5-32-544:(OI)(CI)(F)' '*S-1-5-18:(OI)(CI)(F)' '*S-1-5-32-545:(OI)(CI)(RX)' | Out-Null
            if ($LASTEXITCODE -ne 0) { throw "icacls on $vconf failed ($LASTEXITCODE)" }
            # Apollo keeps the upstream file names; Vessel's copies take its own names.
            $seed = [ordered]@{
                'sunshine.conf'       = 'vessel.conf'
                'apps.json'           = 'apps.json'
                'sunshine_state.json' = 'vessel_state.json'
                'credentials'         = 'credentials'
            }
            foreach ($item in $seed.Keys) {
                $src = Join-Path $ApolloDir "config\$item"
                $dst = Join-Path $vconf $seed[$item]
                if (Test-Path $src) { Copy-Item $src $dst -Recurse -Force; Write-Log "seeded $($seed[$item]) in $vconf from Apollo's $item" }
            }
            # Builds before the default moved to 47989 used 48989. Pinning keeps Apollo's ports either
            # way, so existing clients still find the host.
            $vconfFile = Join-Path $vconf 'vessel.conf'
            if (-not (Select-String -Path $vconfFile -Pattern '^\s*port\s*=' -Quiet -ErrorAction SilentlyContinue)) {
                Add-Content -Path $vconfFile -Value 'port = 47989'
                Write-Log 'pinned port = 47989 in the Vessel config'
            }
        }
        $bin = '"' + (Join-Path $VesselDir 'tools\vessel-svc.exe') + '"'
        if (-not (Get-Service VesselService -ErrorAction SilentlyContinue)) {
            New-Service -Name VesselService -DisplayName 'Vessel Service' -BinaryPathName $bin -StartupType Manual | Out-Null
            Write-Log 'registered VesselService (manual start)'
        } else {
            # An existing registration may still point at the pre-rename sunshinesvc.exe.
            & sc.exe config VesselService binPath= $bin | Out-Null
            if ($LASTEXITCODE -ne 0) { throw "sc.exe config VesselService failed ($LASTEXITCODE)" }
            Write-Log "VesselService binary path set to $bin"
        }
        # All-users Start Menu entry for the admin panel. The install runs as SYSTEM, so a per-user
        # Start Menu would land in SYSTEM's profile where nobody sees it.
        $adminExe = Join-Path $VesselDir 'admin\vessel-admin.exe'
        if (Test-Path $adminExe) {
            $programs = Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs'
            $lnkPath = Join-Path $programs 'Vessel.lnk'
            $shell = New-Object -ComObject WScript.Shell
            $lnk = $shell.CreateShortcut($lnkPath)
            $lnk.TargetPath = $adminExe
            $lnk.WorkingDirectory = Split-Path -Parent $adminExe
            $lnk.IconLocation = "$adminExe,0"
            $lnk.Description = 'Vessel admin panel'
            $lnk.Save()
            [void][System.Runtime.InteropServices.Marshal]::ReleaseComObject($shell)
            Write-Log "Start Menu shortcut written: $lnkPath"
        } else {
            Write-Log 'admin\vessel-admin.exe not in the staged tree; no Start Menu shortcut'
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
