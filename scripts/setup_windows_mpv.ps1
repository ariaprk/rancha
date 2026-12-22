# Sets up the Windows libmpv development folder used by app/CMakeLists.txt (RANCHA_MPV_DIR, default .devtools\mpv):
#   include\mpv\*.h, libmpv-2.dll, and an MSVC import library mpv.lib made from the DLL's exports.
#
# The DLL is the LGPLv2.1+ libmpv build from https://github.com/zhongfly/mpv-winbuild (mpv-dev-lgpl-x86_64-*.7z).
# That project keeps only the newest releases, so the script asks the GitHub API for the latest release and checks
# the file against the release's sha256.txt. Pass -Version and optionally -Sha256 to pin a specific build.
# libmpv-2.dll imports vulkan-1.dll directly, and Windows only has that loader when a GPU driver brought it; the
# official Khronos/LunarG Vulkan runtime loader (MIT/Apache-2.0) is downloaded too and copied next to libmpv-2.dll
# together with its license text, so the DLL loads even on a build machine or PC without a Vulkan driver installed.
#
# Local Windows build (PowerShell 7 or Windows PowerShell 5.1, 7-Zip and Visual Studio Build Tools):
#   pwsh -NoProfile -ExecutionPolicy Bypass -File scripts\setup_windows_mpv.ps1
param(
    [string]$Dest = "",
    [string]$Version = "",
    [string]$Sha256 = ""
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $Dest) { $Dest = Join-Path $repoRoot '.devtools\mpv' }
$Dest = [System.IO.Path]::GetFullPath($Dest)
$cache = Join-Path $repoRoot '.devtools\mpv-download'
New-Item -ItemType Directory -Force -Path $cache, $Dest | Out-Null

function Get-Curl([string[]]$Arguments) {
    $out = & curl.exe -fsSL -A 'Rancha' --retry 3 --retry-delay 2 @Arguments
    if ($LASTEXITCODE -ne 0) { throw "curl.exe failed ($LASTEXITCODE): $($Arguments -join ' ')" }
    return $out
}

$api = if ($Version) {
    "https://api.github.com/repos/zhongfly/mpv-winbuild/releases/tags/$Version"
} else {
    'https://api.github.com/repos/zhongfly/mpv-winbuild/releases/latest'
}
$releaseJson = (Get-Curl @($api)) -join "`n"
$release = $releaseJson | ConvertFrom-Json
if (-not $release -or -not $release.assets) { throw "No release assets returned by $api" }

$asset = $release.assets | Where-Object {
    $_.name -match '^mpv-dev-lgpl-x86_64-\d{8}-git-[0-9a-f]+\.7z$'
} | Select-Object -First 1
if (-not $asset) { throw "The release $($release.tag_name) has no mpv-dev-lgpl-x86_64 archive" }

$archive = Join-Path $cache $asset.name
$expected = ''
$shaAsset = $release.assets | Where-Object { $_.name -eq 'sha256.txt' } | Select-Object -First 1
if ($shaAsset) {
    $shaText = (Get-Curl @($shaAsset.browser_download_url)) -join "`n"
    foreach ($line in ($shaText -split "`n")) {
        if ($line -match '^\s*([0-9a-fA-F]{64})\s+\*?(.+?)\s*$' -and $Matches[2] -eq $asset.name) {
            $expected = $Matches[1].ToLowerInvariant()
            break
        }
    }
    if (-not $expected) { throw "sha256.txt has no entry for $($asset.name)" }
}
if ($Sha256 -and $expected -and ($expected -ne $Sha256.ToLowerInvariant())) {
    throw "sha256.txt says $expected, but the pinned checksum is $Sha256"
}
if ($Sha256 -and -not $expected) { $expected = $Sha256.ToLowerInvariant() }

function Test-Archive([string]$Path) {
    if (-not (Test-Path $Path)) { return $false }
    if (-not $expected) { return $true }
    return ((Get-FileHash $Path -Algorithm SHA256).Hash.ToLowerInvariant() -eq $expected)
}

if (-not (Test-Archive $archive)) {
    Write-Host "Downloading $($asset.name)…"
    & curl.exe -fL --retry 3 --retry-delay 2 -A 'Rancha' -o $archive $asset.browser_download_url
    if ($LASTEXITCODE -ne 0) { throw "Could not download $($asset.browser_download_url)" }
    if (-not (Test-Archive $archive)) { throw "Checksum mismatch for $archive" }
}

$sevenZip = (Get-Command 7z.exe -ErrorAction SilentlyContinue).Source
if (-not $sevenZip) {
    foreach ($p in @("$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe")) {
        if (Test-Path $p) { $sevenZip = $p; break }
    }
}
if (-not $sevenZip) {
    $candidate = Get-ChildItem "$env:ProgramFiles\7-Zip" -Filter 7z.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($candidate) { $sevenZip = $candidate.FullName }
}
if (-not $sevenZip) { throw '7-Zip (7z.exe) is needed to unpack libmpv; install it with: choco install 7zip' }

$unpack = Join-Path $cache 'unpacked'
if (Test-Path $unpack) { Remove-Item -Recurse -Force $unpack }
New-Item -ItemType Directory -Force -Path $unpack | Out-Null
& $sevenZip x -y "-o$unpack" $archive | Out-Null
if ($LASTEXITCODE -ne 0) { throw "Could not unpack $archive" }

$header = Get-ChildItem $unpack -Recurse -Filter client.h |
    Where-Object { $_.Directory.Name -eq 'mpv' } | Select-Object -First 1
$dll = Get-ChildItem $unpack -Recurse -Filter libmpv-2.dll | Select-Object -First 1
if (-not $header -or -not $dll) { throw "The libmpv archive is missing include/mpv/client.h or libmpv-2.dll" }

$inc = Join-Path $Dest 'include'
New-Item -ItemType Directory -Force -Path $inc | Out-Null
$incMpv = Join-Path $inc 'mpv'
if (Test-Path $incMpv) { Remove-Item -Recurse -Force $incMpv }
Copy-Item -Recurse -Force $header.Directory.FullName $incMpv
Copy-Item -Force $dll.FullName (Join-Path $Dest 'libmpv-2.dll')

# Vulkan loader imported by libmpv-2.dll: same archive layout/version as https://sdk.lunarg.com/sdk/download/latest/windows/
$vulkanVersion = '1.4.370.0'
$vulkanZip = Join-Path $cache "VulkanRT-X64-$vulkanVersion-Components.zip"
$vulkanSha = 'c6da9e9a9cd77302e93fa4d1c5e1bbe7587abad80108d5dbebebe0d9ee9dd82f'
$haveVulkan = (Test-Path $vulkanZip) -and ((Get-FileHash $vulkanZip -Algorithm SHA256).Hash.ToLowerInvariant() -eq $vulkanSha)
if (-not $haveVulkan) {
    Write-Host "Downloading Vulkan runtime $vulkanVersion…"
    & curl.exe -fL --retry 3 --retry-delay 2 -A 'Rancha' -o $vulkanZip `
        "https://sdk.lunarg.com/sdk/download/$vulkanVersion/windows/vulkan-runtime-components.zip"
    if ($LASTEXITCODE -ne 0) { throw 'Could not download the Vulkan runtime components' }
    if ((Get-FileHash $vulkanZip -Algorithm SHA256).Hash.ToLowerInvariant() -ne $vulkanSha) {
        throw "Checksum mismatch for $vulkanZip"
    }
}
$vulkanUnpack = Join-Path $cache "vulkan-$vulkanVersion"
if (Test-Path $vulkanUnpack) { Remove-Item -Recurse -Force $vulkanUnpack }
New-Item -ItemType Directory -Force -Path $vulkanUnpack | Out-Null
$vulkanRoot = "VulkanRT-X64-$vulkanVersion-Components"
& $sevenZip x -y "-o$vulkanUnpack" $vulkanZip "$vulkanRoot\x64\vulkan-1.dll" "$vulkanRoot\VulkanRT-License.txt" | Out-Null
if ($LASTEXITCODE -ne 0) { throw "Could not unpack the Vulkan runtime from $vulkanZip" }
$vulkanDll = Join-Path $vulkanUnpack "$vulkanRoot\x64\vulkan-1.dll"
$vulkanLicense = Join-Path $vulkanUnpack "$vulkanRoot\VulkanRT-License.txt"
if (-not (Test-Path $vulkanDll)) { throw 'The Vulkan runtime archive has no x64/vulkan-1.dll' }
Copy-Item -Force $vulkanDll (Join-Path $Dest 'vulkan-1.dll')
if (Test-Path $vulkanLicense) { Copy-Item -Force $vulkanLicense (Join-Path $Dest 'VulkanRT-License.txt') }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'Visual Studio Build Tools (vswhere.exe) not found' }
$vsPath = & $vswhere -latest -products * -property installationPath
if (-not $vsPath) { throw 'Visual Studio installation not found' }
$dumpbin = Get-ChildItem (Join-Path $vsPath 'VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe') |
    Sort-Object FullName -Descending | Select-Object -First 1
$libExe = Get-ChildItem (Join-Path $vsPath 'VC\Tools\MSVC\*\bin\Hostx64\x64\lib.exe') |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $dumpbin -or -not $libExe) { throw 'dumpbin.exe or lib.exe not found under Visual Studio' }

$exports = @()
foreach ($line in (& $dumpbin.FullName /nologo /exports $dll.FullName)) {
    if ($line -match '^\s*\d+\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+(mpv_[A-Za-z0-9_]+)\s*$') {
        $exports += $Matches[1]
    }
}
$exports = @($exports | Sort-Object -Unique)
if ($exports.Count -lt 20) { throw "Could not read the libmpv exports from $($dll.FullName)" }

$def = Join-Path $Dest 'libmpv.def'
$defLines = @('LIBRARY libmpv-2.dll', 'EXPORTS') + $exports
Set-Content -Path $def -Value $defLines -Encoding Ascii
$mpvLib = Join-Path $Dest 'mpv.lib'
& $libExe.FullName /nologo /machine:x64 "/def:$def" "/out:$mpvLib"
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $mpvLib)) { throw 'Could not create mpv.lib from the libmpv exports' }

Write-Host "libmpv ready in $Dest ($($exports.Count) exports, $($asset.name))"
