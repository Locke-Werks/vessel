<#
.SYNOPSIS
Assembles the installer payload from a built host and a deployed admin panel.

.DESCRIPTION
Produces the tree that lwforge packages, byte for byte what lands in Program Files\Vessel:

  - `cmake --install` of the host build (vessel.exe, tools, assets, scripts, drivers\vcam, and admin\
    from admin/build/deploy, which scripts/deploy-admin.ps1 must already have produced)
  - tools\vessel-setup.exe, the hook binary, built static against the OS only
  - drivers\sudovda completed from the pinned Apollo release: the repo carries the INF and scripts but
    not the driver DLL, its catalog or nefconc.exe
  - LICENSE

The payload must never contain config\. That directory belongs to the machine; vessel.exe writes its
defaults into it on first start, so a fresh install carries none of the developer's settings.

Also writes <OutDir>.unsigned.txt, the absolute paths of every PE in the payload that still needs an
Authenticode signature. Already-signed third-party binaries and the catalog-signed SudoVDA driver are
left out: re-signing the driver DLL would change its hash and break the catalog.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$OutDir,
    [string]$HostBuild,
    [string]$Prefix = 'C:\msys64\ucrt64',
    [string]$ApolloInstaller
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $HostBuild) { $HostBuild = Join-Path $repo 'host\build' }
$bin = Join-Path $Prefix 'bin'

# Pinned: the SudoVDA files are taken from this exact installer. The INF in host/src_assets matches it.
$apolloTag = 'v0.4.6'
$apolloAsset = 'Apollo-0.4.6.exe'
$apolloSha256 = '42B2AEFAACB3474511517A56B96EE9F0517F30AC38B5DD2FDA9FD5B478F5021A'

if (Test-Path $OutDir) { Remove-Item -Recurse -Force $OutDir }
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path

& cmake --install $HostBuild --prefix $OutDir
if ($LASTEXITCODE -ne 0) { throw "cmake --install failed ($LASTEXITCODE)" }

foreach ($required in 'vessel.exe', 'tools\vessel-svc.exe', 'admin\vessel-admin.exe',
                      'drivers\vcam\vessel-camera.dll', 'drivers\vcam\vessel-camera-register.exe') {
    if (-not (Test-Path (Join-Path $OutDir $required))) { throw "payload is missing $required" }
}

$setupSrc = Join-Path $PSScriptRoot 'vessel-setup\vessel-setup.cpp'
& (Join-Path $bin 'g++.exe') -std=c++20 -O2 -Wall -Wextra -static -municode -s `
    -o (Join-Path $OutDir 'tools\vessel-setup.exe') $setupSrc -lsetupapi
if ($LASTEXITCODE -ne 0) { throw "vessel-setup build failed ($LASTEXITCODE)" }

# A pre_install hook runs before anything else is extracted, so it may import nothing but the OS.
$imports = & (Join-Path $bin 'objdump.exe') -p (Join-Path $OutDir 'tools\vessel-setup.exe') |
    Select-String 'DLL Name:\s*(\S+)' | ForEach-Object { $_.Matches[0].Groups[1].Value }
$foreign = $imports | Where-Object { $_ -notmatch '^(kernel32|advapi32|setupapi|api-ms-win-.*)\.dll$' }
if ($foreign) { throw "vessel-setup.exe imports non-OS DLLs: $($foreign -join ', ')" }

if (-not $ApolloInstaller) {
    $cache = Join-Path $repo 'packaging\windows\build'
    New-Item -ItemType Directory -Force $cache | Out-Null
    $ApolloInstaller = Join-Path $cache $apolloAsset
    if (-not (Test-Path $ApolloInstaller)) {
        & gh release download $apolloTag --repo ClassicOldSong/Apollo --pattern $apolloAsset --dir $cache
        if ($LASTEXITCODE -ne 0) { throw "downloading $apolloAsset failed ($LASTEXITCODE)" }
    }
}
$hash = (Get-FileHash -Algorithm SHA256 $ApolloInstaller).Hash
if ($hash -ne $apolloSha256) { throw "$ApolloInstaller has SHA-256 $hash, expected $apolloSha256" }

$sevenZip = (Get-Command 7z -ErrorAction SilentlyContinue).Source
if (-not $sevenZip) { $sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe' }
$extract = Join-Path ([IO.Path]::GetTempPath()) ("vessel-apollo-" + [Guid]::NewGuid().ToString('N'))
& $sevenZip x -y "-o$extract" $ApolloInstaller 'drivers\sudovda\*' | Out-Null
if ($LASTEXITCODE -ne 0) { throw "extracting SudoVDA from $ApolloInstaller failed ($LASTEXITCODE)" }
$vdaDst = Join-Path $OutDir 'drivers\sudovda'
foreach ($f in 'SudoVDA.dll', 'SudoVDA.inf', 'sudovda.cat', 'sudovda.cer', 'nefconc.exe') {
    Copy-Item (Join-Path $extract "drivers\sudovda\$f") $vdaDst -Force
}
Remove-Item -Recurse -Force $extract

Copy-Item (Join-Path $repo 'LICENSE') $OutDir

if (Test-Path (Join-Path $OutDir 'config')) { throw 'payload contains config\; it must not ship' }

$unsigned = Get-ChildItem $OutDir -Recurse -File -Include *.exe, *.dll |
    Where-Object { $_.FullName -notlike (Join-Path $vdaDst '*') } |
    Where-Object { (Get-AuthenticodeSignature $_.FullName).Status -ne 'Valid' } |
    ForEach-Object { $_.FullName }
$listFile = "$OutDir.unsigned.txt"
Set-Content -Path $listFile -Value $unsigned -Encoding ASCII
Write-Host "staged $OutDir; $(@($unsigned).Count) binaries to sign, listed in $listFile"
