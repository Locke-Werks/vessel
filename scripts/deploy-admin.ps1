<#
.SYNOPSIS
Builds the Qt admin panel (Release) and assembles a self-contained copy of it with its runtime.

.DESCRIPTION
Output goes to admin/build/deploy (or -OutDir). The host's Windows install rules pick that directory up
and install it as <prefix>/admin, so `cmake --install` of the host produces a tree whose tray can launch
admin/vessel-admin.exe.

windeployqt copies the Qt modules, plugins and QML imports, but not the MSYS2 libraries Qt itself links
against (ICU, zstd, harfbuzz, freetype and so on). Those are resolved afterwards by walking the PE import
tables with objdump and copying anything that comes from the toolchain prefix, until nothing is missing.

Must stay compatible with Windows PowerShell 5.1.
#>
[CmdletBinding()]
param(
    [string]$Prefix = 'C:\msys64\ucrt64',
    [string]$OutDir,
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$adminSrc = Join-Path $repo 'admin'
$buildDir = Join-Path $adminSrc 'build'
if (-not $OutDir) { $OutDir = Join-Path $buildDir 'deploy' }
$bin = Join-Path $Prefix 'bin'
# windeployqt runs qmlimportscanner by bare name, and MSYS2 keeps it in libexec, not bin.
$env:PATH = "$bin;" + (Join-Path $Prefix 'share\qt6\bin') + ";$env:PATH"

if (-not $SkipBuild) {
    & cmake -S $adminSrc -B $buildDir -G Ninja -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw "admin configure failed ($LASTEXITCODE)" }
    & cmake --build $buildDir
    if ($LASTEXITCODE -ne 0) { throw "admin build failed ($LASTEXITCODE)" }
}

if (Test-Path $OutDir) { Remove-Item -Recurse -Force $OutDir }
New-Item -ItemType Directory -Force $OutDir | Out-Null
Copy-Item (Join-Path $buildDir 'vessel-admin.exe') $OutDir

& (Join-Path $bin 'windeployqt6.exe') --release --qmldir (Join-Path $adminSrc 'qml') --no-translations `
    --compiler-runtime (Join-Path $OutDir 'vessel-admin.exe')
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed ($LASTEXITCODE)" }

# MSYS2's Qt resolves its paths relative to <dir of Qt6Core.dll>\.., which in a flat deploy points at
# nothing and leaves every QML import missing. Pin them to the deploy directory.
Set-Content -Path (Join-Path $OutDir 'qt.conf') -Encoding ASCII -Value @(
    '[Paths]', 'Prefix = .', 'Plugins = .', 'QmlImports = qml'
)

# DLLs Windows provides; anything else not found in the prefix is reported rather than ignored.
$objdump = Join-Path $bin 'objdump.exe'
$copied = 0
do {
    $added = 0
    $present = @{}
    Get-ChildItem $OutDir -Recurse -Include *.dll, *.exe | ForEach-Object { $present[$_.Name.ToLower()] = $true }
    $wanted = @{}
    Get-ChildItem $OutDir -Recurse -Include *.dll, *.exe | ForEach-Object {
        & $objdump -p $_.FullName | Select-String 'DLL Name:\s*(\S+)' | ForEach-Object {
            $wanted[$_.Matches[0].Groups[1].Value.ToLower()] = $true
        }
    }
    foreach ($dll in $wanted.Keys) {
        if ($present.ContainsKey($dll)) { continue }
        $src = Join-Path $bin $dll
        if (Test-Path $src) {
            Copy-Item $src $OutDir
            $present[$dll] = $true
            $added++
        }
    }
    $copied += $added
} while ($added -gt 0)

Write-Host "admin deployed to $OutDir ($copied toolchain DLLs added after windeployqt)"
