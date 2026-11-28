# Builds dist\Bruma-<version>.zip from the Release build: Bruma.exe, BrumaGuard.exe, BrumaSetup.exe
# and version.txt. The version comes from project(Bruma VERSION ...) in CMakeLists.txt, so the zip,
# the exes and the release tag always agree.
#
#   tools\package.ps1            package what is already built
#   tools\package.ps1 -Build     configure and build Release first
param([switch]$Build)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$cmake = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmake -notmatch 'project\(Bruma VERSION (\d+\.\d+\.\d+)') { throw 'No project(Bruma VERSION x.y.z) in CMakeLists.txt' }
$version = $Matches[1]

if ($Build) {
    Push-Location $root
    try {
        cmake --preset windows-x64
        if ($LASTEXITCODE -ne 0) { throw 'cmake configure failed' }
        cmake --build --preset windows-x64
        if ($LASTEXITCODE -ne 0) { throw 'cmake build failed' }
    } finally { Pop-Location }
}

$release = Join-Path $root 'build\windows-x64\Release'
$files = 'Bruma.exe', 'BrumaGuard.exe', 'BrumaSetup.exe', 'BrumaDialog.dll'
foreach ($f in $files) {
    if (-not (Test-Path (Join-Path $release $f))) { throw "$f is not built; run tools\package.ps1 -Build" }
}

$stage = Join-Path $root "dist\stage-$version"
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $stage | Out-Null
foreach ($f in $files) { Copy-Item (Join-Path $release $f) $stage }
# No trailing newline: the installer reads the first line.
[System.IO.File]::WriteAllText((Join-Path $stage 'version.txt'), $version)

$zip = Join-Path $root "dist\Bruma-$version.zip"
Remove-Item $zip -Force -ErrorAction SilentlyContinue
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Remove-Item $stage -Recurse -Force

$sha = [System.Security.Cryptography.SHA256]::Create()
$hash = ([BitConverter]::ToString($sha.ComputeHash([System.IO.File]::ReadAllBytes($zip)))).Replace('-', '').ToLower()
Write-Host "Packaged $zip"
Write-Host "sha256  $hash"
$zip
