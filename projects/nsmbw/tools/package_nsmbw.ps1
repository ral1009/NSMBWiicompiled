# Assembles a folder someone else can run: build_nsmbw\NSMBWCompiled.exe plus every file it
# loads from its own directory, and nothing else (no logs, shots, profiles, or nsmbw_data -
# that folder holds this machine's shader cache and controller bindings and is recreated on
# first run). Writes dist\NSMBWCompiled\ and dist\NSMBWCompiled-<commit>.zip.
#
#   .\projects\nsmbw\tools\package_nsmbw.ps1
#   .\projects\nsmbw\tools\package_nsmbw.ps1 -Private
#
# -Private builds the developer's own no-setup folder instead (dist\NSMBWCompiled-private\, not
# zipped, NOT for sharing - it contains the extracted game): the same files plus portable.txt, so
# Config.toml, the NAND save and controller bindings live in UserData\ next to the exe; the
# extracted disc in disc\ with UserData\Config.toml's dvd_root = '../disc' (relative paths resolve
# from the config file's folder); the HD pack in nsmbw_data\texture_replacements\ with
# texture_replacements = true; and copies of the current save and controls.
#
# Why an explicit required list: inside this checkout, the runtime falls back to
# runtime\assets\ for wii_bootstrap and dsp_coef.bin, so a missing file never shows up here. The
# first run on another PC (2026-09-27) failed on both, one launch at a time. Test a package from
# a folder OUTSIDE the repo, or that same fallback hides the gap again.
#
# The public package is built from build_release\ (configured with -DNSMBW_RELEASE=ON: no console
# window, log file) and ships DolphinTool.exe from dolphin_tool\ (gitignored; copy
# it out of an official Dolphin x64 release together with Dolphin's license), which the launcher's
# setup screen (nsmbw_launcher_setup.cpp) uses to extract the player's disc image.
param(
    # Default: NSMBW_VERSION_DOT in runtime/cmake/NsmbwProduct.cmake, the one place the version is set.
    [string]$Version = "",
    [string]$OutDir = "",
    [switch]$Private,
    [string]$DiscDir = "",        # -Private: extracted disc (sys\ + files\); default NSMBW-Files
    [string]$TexturePackDir = "", # -Private: folder holding the pack's SMN\; default build_nsmbw\nsmbw_data\texture_replacements
    # The x86-64-v2 build for CPUs without AVX2 (configured like the main build plus
    # -DMKW_HOST_ISA=v2). Shipped as NSMBWCompiled-compat.exe; the main exe starts it by itself
    # on such a CPU (host_cpu_baseline.cpp). Default build_release_compat\, or build_compat\ for -Private.
    [string]$CompatBuildDir = "",
    # The USA rev 1 game (configured like the main build plus -DNSMBW_GAME_VERSION=E1; see
    # docs/BUILDING.md). Its NSMBWCompiled-E1.dll is copied next to the PAL one, and the launcher
    # loads whichever matches the player's disc. Default build_release-E1\, or build_nsmbw-E1\ for -Private.
    [string]$UsaBuildDir = ""
)
$ErrorActionPreference = 'Stop'
$tools = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Resolve-Path (Join-Path $tools "..\..\..")
if (-not $Version) {
    $cmakeFile = Join-Path $root 'runtime\cmake\NsmbwProduct.cmake'
    $m = Select-String -Path $cmakeFile -Pattern 'set\(NSMBW_VERSION_DOT "([0-9.]+)"\)' | Select-Object -First 1
    if (-not $m) { throw "No NSMBW_VERSION_DOT line in $cmakeFile" }
    $Version = $m.Matches[0].Groups[1].Value
}
$B = Join-Path $root $(if ($Private) { "build_nsmbw" } else { "build_release" })
if ($CompatBuildDir -eq "") { $CompatBuildDir = Join-Path $root $(if ($Private) { "build_compat" } else { "build_release_compat" }) }
if ($UsaBuildDir -eq "") { $UsaBuildDir = Join-Path $root $(if ($Private) { "build_nsmbw-E1" } else { "build_release-E1" }) }
foreach ($build in @($B, $CompatBuildDir, $UsaBuildDir, ($CompatBuildDir + '-E1'))) {
    foreach ($j1Output in @('J1_TRANSLATION_RESEARCH.txt', 'NSMBW_EXPERIMENTAL_J1.txt', 'NSMBWCompiled-J1.dll', 'NSMBWCompiled-J1-compat.dll')) {
        if (Test-Path (Join-Path $build $j1Output)) { throw "J1 research outputs are not for packaging." }
    }
    foreach ($kOutput in @('K_TRANSLATION_RESEARCH.txt', 'NSMBW_EXPERIMENTAL_K.txt', 'NSMBWCompiled-K.dll', 'NSMBWCompiled-K-compat.dll')) {
        if (Test-Path (Join-Path $build $kOutput)) { throw "K research outputs are not for packaging." }
    }
    foreach ($wOutput in @('W_TRANSLATION_RESEARCH.txt', 'NSMBW_EXPERIMENTAL_W.txt', 'NSMBWCompiled-W.dll', 'NSMBWCompiled-W-compat.dll')) {
        if (Test-Path (Join-Path $build $wOutput)) { throw "W research outputs are not for packaging." }
    }
    if ((Test-Path (Join-Path $build 'NSMBW_EXPERIMENTAL_E2.txt')) -or (Test-Path (Join-Path $build 'NSMBW_EXPERIMENTAL_J2.txt')) -or (Test-Path (Join-Path $build 'NSMBW_EXPERIMENTAL_P2.txt'))) {
        throw "Experimental E2/J2/P2 outputs in $build require the separate local testing package."
    }
}
$dolphin = Join-Path $root "dolphin_tool"
if (-not $Private -and -not (Test-Path (Join-Path $dolphin 'DolphinTool.exe'))) {
    throw "dolphin_tool\DolphinTool.exe is missing - the release needs it to extract the player's disc."
}
if ($OutDir -eq "") { $OutDir = Join-Path $root "dist" }

# Everything the exe needs next to it. The DLLs are the ones it imports that Windows doesn't
# ship (checked with llvm-objdump -p); any other *.dll in build_nsmbw is copied too.
$required = @(
    'NSMBWCompiled.exe',                        # the launcher (nsmbw_launcher.cpp)
    'NSMBWCompiled-P1.dll',                     # the game: PAL rev 1, AVX2 build
    'SDL3.dll', 'webgpu_dawn.dll', 'dxcompiler.dll', 'dxil.dll',
    'libc++.dll', 'libunwind.dll', 'libpng16.dll', 'libz.dll',
    'dsp_coef.bin',                             # AX mixer resampling table (ax_mix.cpp)
    'initial_pipeline_cache.db',                # seed shader recipes (merge_pipeline_cache.py)
    'initial_texture_preload.txt',              # HD-pack files per scene (merge_texture_preload.py)
    'wii_bootstrap\shared2\wc24\nwc24msg.cfg'   # first-run NAND seed (nand_path.h)
)
$missing = $required | Where-Object { -not (Test-Path (Join-Path $B $_)) }
if ($missing) { throw "build_nsmbw is missing: $($missing -join ', ') - rebuild NSMBWCompiled first." }

$pkg = Join-Path $OutDir "NSMBWCompiled"
if (Test-Path $pkg) { Remove-Item -Recurse -Force $pkg -Confirm:$false }
New-Item -ItemType Directory -Force $pkg | Out-Null
Copy-Item (Join-Path $B 'NSMBWCompiled.exe'), (Join-Path $B 'dsp_coef.bin'), (Join-Path $B 'initial_pipeline_cache.db'), (Join-Path $B 'initial_texture_preload.txt') $pkg
Get-ChildItem $B -Filter *.dll | Copy-Item -Destination $pkg
# Optional: without it the package still works on AVX2 CPUs; older ones get the "unsupported
# processor" box. Since 2026-11-14 the game is a DLL: the compat build (-DMKW_HOST_ISA=v2) makes
# NSMBWCompiled-P1-compat.dll, and the launcher loads it on such a CPU. It shares every other file.
$compatDll = Join-Path $CompatBuildDir 'NSMBWCompiled-P1-compat.dll'
if (Test-Path $compatDll) {
    $gap = [Math]::Abs(((Get-Item $compatDll).LastWriteTime - (Get-Item (Join-Path $B 'NSMBWCompiled-P1.dll')).LastWriteTime).TotalMinutes)
    if ($gap -gt 60) {
        Write-Warning ("the compat DLL and the main DLL were built {0:N0} minutes apart - rebuild both from the same commit" -f $gap)
    }
    Copy-Item $compatDll $pkg
} else {
    Write-Warning "no compat DLL at $compatDll - CPUs without AVX2 will not run this package"
}
# The USA game (optional): without it, a USA disc gets "this package has no game file for it".
$usaDll = Join-Path $UsaBuildDir 'NSMBWCompiled-E1.dll'
if (Test-Path $usaDll) {
    $gap = [Math]::Abs(((Get-Item $usaDll).LastWriteTime - (Get-Item (Join-Path $B 'NSMBWCompiled-P1.dll')).LastWriteTime).TotalMinutes)
    if ($gap -gt 60) {
        Write-Warning ("the USA DLL and the PAL DLL were built {0:N0} minutes apart - rebuild both from the same commit" -f $gap)
    }
    Copy-Item $usaDll $pkg
} else {
    Write-Warning "no USA DLL at $usaDll - USA discs will not run with this package"
}
# The USA compat build (-DMKW_HOST_ISA=v2 -DNSMBW_GAME_VERSION=E1), for USA discs on CPUs without
# AVX2. Default build_release_compat-E1\, next to the PAL compat folder.
$usaCompatDll = Join-Path ($CompatBuildDir + '-E1') 'NSMBWCompiled-E1-compat.dll'
if (Test-Path $usaCompatDll) {
    Copy-Item $usaCompatDll $pkg
} elseif (Test-Path $usaDll) {
    Write-Warning "no USA compat DLL at $usaCompatDll - USA discs need AVX2 with this package"
}
Copy-Item -Recurse (Join-Path $B 'wii_bootstrap') $pkg
Copy-Item (Join-Path $tools 'PLAYING.txt') $pkg
# RecompLauncher (https://recomplauncher.com) reads this from the release only, never from the repo:
# a zip without it loses Easy Setup and the settings page.
Copy-Item (Join-Path $root 'recomplauncher.json') $pkg

if ($Private) {
    if ($DiscDir -eq "") { $DiscDir = Join-Path $root "NSMBW-Files" }
    if ($TexturePackDir -eq "") { $TexturePackDir = Join-Path $B "nsmbw_data\texture_replacements" }
    if (-not (Test-Path (Join-Path $DiscDir "sys\fst.bin"))) { throw "$DiscDir is not an extracted disc (no sys\fst.bin)" }
    $priv = Join-Path $OutDir "NSMBWCompiled-private"
    if (Test-Path $priv) { Remove-Item -Recurse -Force $priv -Confirm:$false }
    Move-Item $pkg $priv
    Remove-Item (Join-Path $priv 'PLAYING.txt')
    Set-Content -Path (Join-Path $priv 'portable.txt') -Encoding ascii `
        -Value 'Portable install: settings and save live in UserData\ next to the exe.'
    Write-Output "copying the disc ..."
    New-Item -ItemType Directory (Join-Path $priv 'disc') | Out-Null
    Copy-Item -Recurse (Join-Path $DiscDir 'sys'), (Join-Path $DiscDir 'files') (Join-Path $priv 'disc')
    if (Test-Path (Join-Path $TexturePackDir 'SMN')) {
        Write-Output "copying the texture pack ..."
        $tex = Join-Path $priv 'nsmbw_data\texture_replacements'
        New-Item -ItemType Directory -Force $tex | Out-Null
        Copy-Item -Recurse (Join-Path $TexturePackDir 'SMN') $tex
    }
    $user = Join-Path $priv 'UserData'
    New-Item -ItemType Directory -Force $user | Out-Null
    # Single-quoted TOML strings take backslashes literally (PLAYING.txt explains why that matters).
    $config = "[video]`ntexture_replacements = true`n`n[paths]`ndvd_root = '../disc'`n"
    [System.IO.File]::WriteAllText((Join-Path $user 'Config.toml'), $config)
    $appData = Join-Path $env:LOCALAPPDATA 'WiiCompiled'
    $save = Join-Path $appData 'NAND\title\00010004\534d4e50'
    if (Test-Path $save) {
        $dst = Join-Path $user 'NAND\title\00010004'
        New-Item -ItemType Directory -Force $dst | Out-Null
        Copy-Item -Recurse $save $dst
    }
    $controls = Join-Path $appData 'nsmbw_controls.ini'
    if (Test-Path $controls) { Copy-Item $controls $user }
    $files = (Get-ChildItem -Recurse $priv -File).Count
    $mb = (Get-ChildItem -Recurse $priv -File | Measure-Object Length -Sum).Sum / 1MB
    Write-Output ("private folder: {0} files, {1:N0} MB -> {2}" -f $files, $mb, $priv)
    return
}

# Name the zip after the commit, marked -dirty when the exe was built from uncommitted changes,
# so a bug report can be matched to source.
Copy-Item (Join-Path $dolphin 'DolphinTool.exe') $pkg
New-Item -ItemType Directory (Join-Path $pkg 'licenses') | Out-Null
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $pkg 'licenses\NSMBWCompiled-LICENSE.txt')
Copy-Item (Join-Path $root 'projects\nsmbw\assets\hud\LICENSE-fluentui-emoji.txt') (Join-Path $pkg 'licenses\FluentEmoji-LICENSE.txt') # the death counter's skull
Get-ChildItem $dolphin -Filter 'COPYING*' | ForEach-Object { Copy-Item $_.FullName (Join-Path $pkg "licenses\Dolphin-$($_.Name).txt") }
# What each program file should contain: after a crash the game checks itself against this list and
# says when a file is damaged (nsmbw_file_check.cpp, GitHub issue 47).
$sums = Get-ChildItem $pkg -File | Where-Object { $_.Extension -in '.exe', '.dll', '.bin' } |
    ForEach-Object { "$((Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLower())  $($_.Name)" }
[System.IO.File]::WriteAllLines((Join-Path $pkg 'checksums.txt'), [string[]]$sums)
$commit = (git -C $root rev-parse --short HEAD).Trim()
if (git -C $root status --porcelain --untracked-files=no) { $commit += '-dirty' }
$zip = Join-Path $OutDir "NSMBWCompiled-v$Version-$commit.zip"
if (Test-Path $zip) { Remove-Item $zip -Confirm:$false }
Compress-Archive -Path $pkg -DestinationPath $zip
$files = (Get-ChildItem -Recurse $pkg -File).Count
Write-Output ("{0} files -> {1} ({2:N0} MB)" -f $files, $zip, ((Get-Item $zip).Length / 1MB))
