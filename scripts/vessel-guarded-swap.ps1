<#
.SYNOPSIS
Replaces the installed Vessel host with a staged build, restoring the previous build unattended unless the new
one comes up healthy.

.DESCRIPTION
The streaming host is usually the only remote path into this machine, so a deploy must never depend on the
stream, or on the session that requested it, staying up. Run it through Start-VesselSwap.ps1, which launches
this script as a detached SYSTEM scheduled task.

Modes:
  deploy    Back up the installed tree, copy the staged tree over it, restart VesselService and wait for
            health. Kept only if healthy; otherwise the backed-up tree is put back and restarted.
  rollback  Put the tree from the last deploy's backup back and restart VesselService.

The live config in ConfigDir (settings, apps, paired clients, credentials) is never copied or replaced, so a
deploy or rollback keeps every pairing.

Health means: a vessel.exe started after the deploy, the config port listens, the encoder probe found NVENC,
and with -RequireStream a client has connected to this process (or the keep-flag file exists).

Must stay compatible with Windows PowerShell 5.1: SYSTEM cannot run the Store copy of pwsh.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('deploy', 'rollback')]
    [string]$Mode,
    [string]$StageDir,
    [int]$HealthSeconds = 300,
    [switch]$RequireStream,
    # Forces the health check to fail, to prove the rollback path without a broken build.
    [switch]$SimulateFailure,
    [string]$VesselDir = 'C:\Program Files\Vessel',
    [string]$StateDir = 'C:\ProgramData\Vessel\swap',
    [string]$ConfigDir = 'C:\ProgramData\Vessel\config'
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $StateDir | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$logFile = Join-Path $StateDir "swap-$stamp-$Mode.log"
$keepFlag = Join-Path $StateDir 'keep'
$backupDir = Join-Path $StateDir 'previous'
$vesselLog = Join-Path $ConfigDir 'vessel.log'

function Write-Log([string]$msg) {
    $line = '{0} {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $msg
    Add-Content -Path $logFile -Value $line
    Write-Host $line
}

function Get-HostProcess {
    Get-CimInstance Win32_Process -Filter "Name = 'vessel.exe'" |
        Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($VesselDir, [StringComparison]::OrdinalIgnoreCase) }
}

function Stop-Vessel {
    Write-Log 'stopping VesselService'
    Stop-Service VesselService -Force -ErrorAction SilentlyContinue
    $deadline = (Get-Date).AddSeconds(45)
    while ((Get-HostProcess) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
    $left = Get-HostProcess
    if ($left) {
        Write-Log 'vessel.exe still running after 45 s; terminating it'
        $left | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
        Start-Sleep -Seconds 2
    }
    # The Windows camera service loads the virtual camera DLL out of the install tree and holds it for as
    # long as it runs; robocopy would otherwise retry that one locked file indefinitely.
    foreach ($svc in 'FrameServerMonitor', 'FrameServer') {
        Stop-Service $svc -Force -ErrorAction SilentlyContinue
    }
}

function Copy-Tree([string]$from, [string]$to) {
    # /XD config: binaries and assets only, never config. /R /W: a file that stays locked fails the copy
    # in seconds instead of robocopy's default of a million 30 s retries.
    robocopy $from $to /MIR /XD config .lw /R:3 /W:2 /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $from -> $to failed ($LASTEXITCODE)" }
}

function Register-Camera {
    $reg = Join-Path $VesselDir 'drivers\vcam\vessel-camera-register.exe'
    if (Test-Path $reg) {
        & $reg *>> $logFile
        Write-Log "camera register exit $LASTEXITCODE"
    }
}

function Start-Vessel {
    $bin = '"' + (Join-Path $VesselDir 'tools\vessel-svc.exe') + '"'
    if (-not (Get-Service VesselService -ErrorAction SilentlyContinue)) {
        New-Service -Name VesselService -DisplayName 'Vessel Service' -BinaryPathName $bin -StartupType Automatic | Out-Null
        Write-Log 'registered VesselService'
    }
    Set-Service VesselService -StartupType Automatic
    Write-Log 'starting VesselService'
    Start-Service VesselService
}

function Test-VesselHealthy([datetime]$since) {
    if ($SimulateFailure) { return 'simulated failure' }
    $p = Get-HostProcess | Select-Object -First 1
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

function Test-ClientConnected {
    # vessel.log starts fresh with each process, so a connect line in it belongs to the new build. Adapter
    # throughput was tried first and misses a connected client looking at a still desktop.
    $text = Get-Content -Path $vesselLog -Raw -ErrorAction SilentlyContinue
    return $text -match 'CLIENT CONNECTED'
}

function Wait-Healthy([datetime]$since) {
    $deadline = $since.AddSeconds($HealthSeconds)
    $why = 'not checked'
    while ((Get-Date) -lt $deadline) {
        $why = Test-VesselHealthy $since
        if (-not $why) {
            if (-not $RequireStream) { return $true }
            if (Test-Path $keepFlag) { Write-Log 'keep-flag present'; return $true }
            if (Test-ClientConnected) { Write-Log 'a client connected'; return $true }
            $why = 'waiting for a client to connect (or create the keep-flag)'
        }
        Start-Sleep -Seconds 3
    }
    Write-Log "health check failed: $why"
    return $false
}

function Restore-Previous {
    if (-not (Test-Path (Join-Path $backupDir 'vessel.exe'))) { throw "no previous build in $backupDir" }
    Stop-Vessel
    Copy-Tree $backupDir $VesselDir
    Write-Log "restored $backupDir to $VesselDir"
    Register-Camera
    Start-Vessel
}

Remove-Item $keepFlag -ErrorAction SilentlyContinue
Write-Log "mode=$Mode stage=$StageDir requireStream=$RequireStream simulateFailure=$SimulateFailure health=${HealthSeconds}s"

switch ($Mode) {
    'deploy' {
        if (-not $StageDir -or -not (Test-Path (Join-Path $StageDir 'vessel.exe'))) { throw "-StageDir has no vessel.exe: $StageDir" }
        $hadPrevious = Test-Path (Join-Path $VesselDir 'vessel.exe')
        if ($hadPrevious) {
            # Backed up before anything stops, so a failed backup leaves the running host alone.
            Copy-Tree $VesselDir $backupDir
            Write-Log "backed up $VesselDir to $backupDir"
        }
        Stop-Vessel
        try {
            New-Item -ItemType Directory -Force $VesselDir | Out-Null
            Copy-Tree $StageDir $VesselDir
            Write-Log "copied $StageDir to $VesselDir"
            Register-Camera
            $since = Get-Date
            Start-Vessel
            $healthy = Wait-Healthy $since
        } catch {
            Write-Log "deploy failed: $_"
            $healthy = $false
        }
        if ($healthy) {
            Write-Log 'RESULT: KEPT'
        } elseif ($hadPrevious) {
            Restore-Previous
            Write-Log 'RESULT: ROLLED BACK'
        } else {
            Write-Log 'RESULT: FAILED (fresh install, nothing to roll back to)'
        }
    }
    'rollback' {
        Restore-Previous
        Write-Log 'RESULT: ROLLED BACK'
    }
}
