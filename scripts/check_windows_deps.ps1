# Checks that a staged Windows build has every DLL that rancha.exe and the DLLs next to it import.
# Usage (from the release workflow, where Visual Studio and dumpbin are installed):
#   pwsh -NoProfile -File scripts/check_windows_deps.ps1 stage/win
param([Parameter(Mandatory = $true)][string]$StageDir)

$ErrorActionPreference = 'Stop'
$stage = (Resolve-Path $StageDir).Path
$files = Get-ChildItem $stage -Recurse -File | Where-Object { $_.Extension -in '.dll', '.exe' }
$names = @{}
foreach ($file in $files) { $names[$file.Name.ToLowerInvariant()] = $true }
$systemDir = Join-Path $env:SystemRoot 'System32'

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found" }
$vsPath = & $vswhere -latest -products * -property installationPath
if (-not $vsPath) { throw "Visual Studio installation not found" }
$dumpbin = Get-ChildItem (Join-Path $vsPath 'VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe') |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $dumpbin) { throw "dumpbin.exe not found" }

$missing = @{}
foreach ($file in $files) {
    $inDeps = $false
    $sawAny = $false
    foreach ($line in (& $dumpbin.FullName /nologo /dependents $file.FullName)) {
        if ($line -match 'Image has the following dependencies:') { $inDeps = $true; continue }
        if (-not $inDeps) { continue }
        if ($line -match '^\s*$') {
            if ($sawAny) { break }
            continue
        }
        if ($line -match '^\s+(\S+\.(?:dll|drv))\s*$') {
            $sawAny = $true
            $dep = $Matches[1]
            $low = $dep.ToLowerInvariant()
            if ($names.ContainsKey($low)) { continue }
            if ($low -like 'api-ms-win-*' -or $low -like 'ext-ms-win-*') { continue }
            if (Test-Path (Join-Path $systemDir $dep)) { continue }
            $missing[$dep] = $file.FullName.Substring($stage.Length).TrimStart('\')
        }
    }
}

if ($missing.Count -gt 0) {
    Write-Host "Missing DLLs:"
    foreach ($dep in ($missing.Keys | Sort-Object)) {
        Write-Host "  $dep (needed by $($missing[$dep]))"
    }
    exit 1
}
Write-Host "All DLL imports are satisfied ($($files.Count) files checked)."
