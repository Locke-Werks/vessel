<#
.SYNOPSIS
Builds the signed Vessel host installer on a developer machine.

.DESCRIPTION
Order matters and is the same as the release workflow:
  1. stage.ps1 assembles the payload
  2. every unsigned payload binary is signed (Forge extracts payload members verbatim, so signing the
     installer does nothing for them)
  3. lwforge packages the payload against the signed lwstub.exe from the pinned Forge release
  4. the installer is signed last, then verified with signtool and `lwforge inspect`

Expects the host built in host/build and the admin panel deployed by scripts/deploy-admin.ps1.
Signing uses Azure Artifact Signing through signtool and the dlib, with AZURE_TENANT_ID,
AZURE_CLIENT_ID and AZURE_CLIENT_SECRET in the environment and signing\metadata.json forcing the
credential chain to EnvironmentCredential. -NoSign produces a --dev build instead.
#>
[CmdletBinding()]
param(
    [string]$Version = '0.0.0',
    [string]$OutDir,
    [string]$ForgeVersion = 'v0.4.1',
    [switch]$NoSign
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$work = Join-Path $PSScriptRoot 'build'
if (-not $OutDir) { $OutDir = Join-Path $work 'dist' }
$stage = Join-Path $work 'stage'
$tools = Join-Path $work "forge-$ForgeVersion"
New-Item -ItemType Directory -Force $work, $OutDir, $tools | Out-Null

function Get-SignTool {
    Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin' -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^10\.' } |
        Sort-Object { [version]$_.Name } -Descending |
        ForEach-Object { Join-Path $_.FullName 'x64\signtool.exe' } |
        Where-Object { Test-Path $_ } |
        Select-Object -First 1
}

function Invoke-Sign([string[]]$Files) {
    $dlib = Join-Path $env:LOCALAPPDATA 'Microsoft\MicrosoftArtifactSigningClientTools\Azure.CodeSigning.Dlib.dll'
    $metadata = Join-Path $repo 'signing\metadata.json'
    foreach ($p in $dlib, $metadata, $script:signtool) {
        if (-not (Test-Path $p)) { throw "not found: $p" }
    }
    foreach ($v in 'AZURE_TENANT_ID', 'AZURE_CLIENT_ID', 'AZURE_CLIENT_SECRET') {
        if (-not [Environment]::GetEnvironmentVariable($v)) { throw "$v is not set" }
    }
    # Batches keep each command line well under the 32K limit.
    for ($i = 0; $i -lt $Files.Count; $i += 25) {
        $batch = $Files[$i..([Math]::Min($i + 24, $Files.Count - 1))]
        & $script:signtool sign /fd SHA256 /tr http://timestamp.acs.microsoft.com /td SHA256 `
            /dlib $dlib /dmdf $metadata @batch
        if ($LASTEXITCODE -ne 0) { throw "signtool sign failed ($LASTEXITCODE)" }
    }
}

if (-not $NoSign) {
    $script:signtool = Get-SignTool
    if (-not $script:signtool) { throw 'signtool.exe not found; install the Windows SDK signing tools' }
}

foreach ($name in 'lwforge.exe', 'lwstub.exe') {
    if (-not (Test-Path (Join-Path $tools $name))) {
        & gh release download $ForgeVersion --repo Locke-Werks/Forge --pattern $name --dir $tools
        if ($LASTEXITCODE -ne 0) { throw "downloading $name failed ($LASTEXITCODE)" }
    }
    $sig = Get-AuthenticodeSignature (Join-Path $tools $name)
    if ($sig.Status -ne 'Valid') { throw "$name from Forge $ForgeVersion is $($sig.Status)" }
}

& (Join-Path $PSScriptRoot 'stage.ps1') -OutDir $stage
$unsigned = @(Get-Content "$stage.unsigned.txt" | Where-Object { $_ })

if (-not $NoSign) {
    Invoke-Sign $unsigned
    $bad = Get-ChildItem $stage -Recurse -File -Include *.exe, *.dll |
        Where-Object { $_.FullName -notlike '*\drivers\sudovda\*' } |
        Where-Object { (Get-AuthenticodeSignature $_.FullName).Status -ne 'Valid' }
    if ($bad) { throw "payload binaries not signed: $($bad.FullName -join ', ')" }
}

# lwforge has no version switch, so a copy of the config carries it. The copy sits beside the
# original because product.icon is resolved relative to the config file.
$config = Join-Path $PSScriptRoot 'installer.generated.toml'
$text = (Get-Content (Join-Path $PSScriptRoot 'installer.toml') -Raw) -replace '(?m)^version\s*=\s*"[^"]*"', "version      = `"$Version`""
[IO.File]::WriteAllText($config, $text, (New-Object Text.UTF8Encoding $false))

$installer = Join-Path $OutDir "Vessel-$Version-Setup.exe"
$forgeArgs = @('build', '--config', $config, '--payload', $stage, '--stub', (Join-Path $tools 'lwstub.exe'),
               '--out', $installer)
if ($NoSign) { $forgeArgs += '--dev' }
& (Join-Path $tools 'lwforge.exe') @forgeArgs
if ($LASTEXITCODE -ne 0) { throw "lwforge build failed ($LASTEXITCODE)" }

if (-not $NoSign) {
    Invoke-Sign @($installer)
    & $script:signtool verify /pa $installer
    if ($LASTEXITCODE -ne 0) { throw "signtool verify failed ($LASTEXITCODE)" }
}

# Signing appends the certificate table after the container; this proves the container is still readable.
& (Join-Path $tools 'lwforge.exe') inspect $installer
if ($LASTEXITCODE -ne 0) { throw 'the installer cannot read its own container' }
Write-Host "installer: $installer"
