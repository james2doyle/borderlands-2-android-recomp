<#
.SYNOPSIS
  Publish guard: refuses game data, recompiled output, binaries and personal paths.
.DESCRIPTION
  -Staged (default, used by .githooks/pre-commit): checks files in the git index.
  -All: checks every tracked + staged file.
  Exit code 1 on any violation.
#>
param([switch]$Staged, [switch]$All)
$ErrorActionPreference = 'Stop'
$root = (git rev-parse --show-toplevel).Trim()
Set-Location $root
if ($All) { $files = git ls-files --cached } else { $files = git diff --cached --name-only --diff-filter=ACMR }
$files = @($files | Where-Object { $_ })
# Tracked text manifests of recovered function starts are legitimately large.
$largeAllow = '^(borderlands(_goty)?_manifest|functions_gaps(_goty)?)\.toml$'

$denyPath = @(
  @{ re = '^game/(?!README\.md$)';               why = 'game files (user supplies their own)' },
  @{ re = '\.(xex|pe)$';                          why = 'game executable / extracted image' },
  @{ re = '^generated/(?!rexglue\.cmake$)';       why = 'recompiled game code (derivative of the XEX)' },
  @{ re = '^(out|artifacts)/';                    why = 'build output / analysis artifacts' },
  @{ re = '\.(exe|dll|pdb|lib|obj|dmp|log|zip|7z)$'; why = 'binaries, dumps, logs, archives' },
  @{ re = '(^|/)(crashdumps|logs|cache|content|shaders?|shader_storage)/'; why = 'runtime data / saves / shader storage' },
  @{ re = '\.bak-';                               why = 'local backups' },
  @{ re = '^tools/rexglue-sdk';                   why = 'SDK binaries/source (downloaded by build.bat)' }
)
$denyText = @(
  @{ re = '[A-Za-z]:\\Users\\';  why = 'absolute user path' },
  @{ re = '(?<![\w.\-])/Users/[^/\s]+/|(?<![\w.\-])/home/[^/\s]+/'; why = 'absolute user path' },
  @{ re = 'OneDrive';            why = 'personal path' }
)
$bad = @()
foreach ($f in $files) {
  foreach ($d in $denyPath) { if ($f -match $d.re) { $bad += "$f : $($d.why)" } }
  if (-not (Test-Path -LiteralPath $f)) { continue }
  $bytes = [IO.File]::ReadAllBytes((Join-Path $root $f))
  if ($bytes.Length -gt 512KB -and $f -notmatch $largeAllow) { $bad += "$f : larger than 512 KB ($($bytes.Length) B)" }
  if ($bytes.Length -ge 4) {
    $magic = [Text.Encoding]::ASCII.GetString($bytes, 0, 4)
    if ($magic -eq 'XEX2' -or $magic.StartsWith('MZ')) { $bad += "$f : binary executable content ($magic)" }
  }
  if ([Array]::IndexOf($bytes, [byte]0) -ge 0) { $bad += "$f : binary (NUL bytes)"; continue }
  if ($f -eq 'scripts/check-publish.ps1') { continue }   # contains the patterns themselves
  $text = [Text.Encoding]::UTF8.GetString($bytes)
  foreach ($d in $denyText) {
    $m = [regex]::Match($text, $d.re)
    if ($m.Success) { $bad += "$f : $($d.why) ('$($m.Value)')" }
  }
}
if ($bad) {
  Write-Host 'check-publish: REFUSED' -ForegroundColor Red
  $bad | Sort-Object -Unique | ForEach-Object { Write-Host "  $_" }
  exit 1
}
Write-Host "check-publish: OK ($($files.Count) files)"
exit 0
