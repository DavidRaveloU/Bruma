# Publishes the current version as a GitHub release: packages the build (tools\package.ps1), tags
# v<version> and uploads dist\Bruma-<version>.zip with `gh`. GitHub computes the SHA-256 digest of
# the asset, which is what Bruma and BrumaSetup check before installing an update.
#
#   tools\publish.ps1 -Build      build Release, package and publish
#   tools\publish.ps1 -DryRun     package and show what would be published
#
# Raise the version in CMakeLists.txt (project(Bruma VERSION x.y.z)) before publishing: a tag that
# already exists is refused, so a release is never overwritten.
param([switch]$Build, [switch]$DryRun)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    $zip = & (Join-Path $PSScriptRoot 'package.ps1') -Build:$Build | Select-Object -Last 1
    $zip = [string]$zip
    if ($zip -notmatch 'Bruma-(\d+\.\d+\.\d+)\.zip$') { throw "Unexpected package name: $zip" }
    $tag = "v$($Matches[1])"

    $dirty = git status --porcelain
    if ($dirty) { Write-Warning 'The working tree has uncommitted changes; the release is built from what is on disk.' }

    $previous = git tag --list 'v*' --sort=-v:refname | Select-Object -First 1
    $range = if ($previous) { "$previous..HEAD" } else { 'HEAD' }
    $notes = Join-Path $root "dist\notes-$tag.md"
    $log = git log $range --pretty=format:'- %s'
    Set-Content $notes -Value @("Changes since $(if ($previous) { $previous } else { 'the start' }):", '', $log) -Encoding UTF8

    if (git tag --list $tag) { throw "The tag $tag already exists. Raise the version in CMakeLists.txt." }
    if ($DryRun) {
        Write-Host "Dry run: would create release $tag with $zip"
        Get-Content $notes
        return
    }
    git tag $tag
    git push origin $tag
    $installer = Join-Path $root "dist\Bruma-Setup-$($tag.Substring(1)).exe"
    gh release create $tag $zip $installer --title "Bruma $tag" --notes-file $notes --latest
    if ($LASTEXITCODE -ne 0) { throw 'gh release create failed' }
    Write-Host "Published $tag"
} finally { Pop-Location }
