# Tests the launcher's update install (nsmbw_launcher_update_install.cpp) end to end, each case in a
# fresh portable copy of build_nsmbw, with a fake v0.5.0 package served by update_test_server.py.
#   powershell -File projects/nsmbw/tools/test_update_install.ps1 [-Work <scratch dir>] [-Port 8767]
# The fake package is the current build plus: a changed PLAYING.txt (an existing file replaced), a
# marker file and licenses\NEW_LICENSE.txt (new file, new folder), zz_lock.txt (last in order), and
# UserData\evil.txt + portable.txt (must be refused: player data).
# Cases:
#   install   Update: download, install, restart; the new process cleans up, does not offer 0.5.0
#             again, and starts the game
#   rollback  zz_lock.txt held open, so the swap fails at the last file: every file put back,
#             including the running exe and the launcher's loaded libc++.dll; the game starts
#   crash     the process is killed after 5 files (NSMBW_UPDATE_CRASH_TEST=5); the next start
#             finishes the install
# Needs the PAL disc in NSMBW-Files\ and Python. Dialogs show on screen for a few seconds.
param([string]$Work = "", [int]$Port = 8767)
$ErrorActionPreference = 'Stop'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..\..')
if (-not $Work) { $Work = Join-Path $env:TEMP 'nsmbw_update_install_test' }
New-Item -ItemType Directory $Work -Force | Out-Null
$B = Join-Path $Root 'build_nsmbw'
$Files = 'NSMBWCompiled.exe','NSMBWCompiled-P1.dll','SDL3.dll','dxcompiler.dll','dxil.dll','libc++.dll','libpng16.dll',
         'libunwind.dll','libz.dll','webgpu_dawn.dll','dsp_coef.bin','initial_pipeline_cache.db','initial_texture_preload.txt'
# Not $P: PowerShell names ignore case, so a $p would overwrite it.
$Port_ = Join-Path $Work 'portable'

function Reset-Portable {
    Get-Process NSMBWCompiled -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Port_*" } | Stop-Process -Force
    Start-Sleep 1
    if (Test-Path $Port_) { Remove-Item $Port_ -Recurse -Force -Confirm:$false }
    New-Item -ItemType Directory $Port_ -Force | Out-Null
    foreach ($f in $Files) { Copy-Item (Join-Path $B $f) $Port_ }
    Copy-Item (Join-Path $B 'wii_bootstrap') $Port_ -Recurse
    Set-Content (Join-Path $Port_ 'portable.txt') '' -Encoding ascii
    Set-Content (Join-Path $Port_ 'PLAYING.txt') 'old 0.3.1' -Encoding ascii
    Set-Content (Join-Path $Port_ 'zz_lock.txt') 'old' -Encoding ascii
}

# The fake package: NSMBWCompiled\<files>, stored (no compression) so it builds quickly.
$pkg = Join-Path $Work 'NSMBWCompiled-v0.5.0-test.zip'
$maker = Join-Path $Work 'make_zip.py'
@'
import os, sys, zipfile
build, out, files = sys.argv[1], sys.argv[2], sys.argv[3].split(",")
with zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as z:
    for f in files:
        z.write(os.path.join(build, f), "NSMBWCompiled/" + f)
    for dirpath, _, names in os.walk(os.path.join(build, "wii_bootstrap")):
        for n in names:
            full = os.path.join(dirpath, n)
            z.write(full, "NSMBWCompiled/" + os.path.relpath(full, build).replace(os.sep, "/"))
    z.writestr("NSMBWCompiled/PLAYING.txt", "new 0.5.0")
    z.writestr("NSMBWCompiled/update_marker.txt", "0.5.0")
    z.writestr("NSMBWCompiled/licenses/NEW_LICENSE.txt", "new folder")
    z.writestr("NSMBWCompiled/zz_lock.txt", "new")
    z.writestr("NSMBWCompiled/UserData/evil.txt", "must not be installed")
    z.writestr("NSMBWCompiled/portable.txt", "must not be installed")
'@ | Set-Content $maker -Encoding ascii
& python -I $maker $B $pkg ($Files -join ',')
$size = (Get-Item $pkg).Length
$sha = (Get-FileHash $pkg -Algorithm SHA256).Hash.ToLower()
$json = Join-Path $Work 'fake_v0.5.0.json'
@"
{ "html_url": "https://github.com/ral1009/NSMBWiicompiled/releases/tag/v0.5.0", "tag_name": "v0.5.0",
  "draft": false, "prerelease": false, "body": "Test release",
  "assets": [ { "name": "NSMBWCompiled-v0.5.0-test.zip", "size": $size, "digest": "sha256:$sha",
                "browser_download_url": "http://127.0.0.1:$Port/ok/NSMBWCompiled-v0.5.0-test.zip" } ] }
"@ | Set-Content $json -Encoding ascii
$server = Start-Process python -ArgumentList @('-I', (Join-Path $PSScriptRoot 'update_test_server.py'), $Port, $pkg) -PassThru -WindowStyle Hidden
Start-Sleep 2

function Launch([string]$name, [hashtable]$extra, [int]$seconds) {
    $vars = @{ NSMBW_AUTO_PRESS_SELFTEST = '1'; NSMBW_UPDATE_URL = $json; NSMBW_SETUP_FOLDER = (Join-Path $Root 'NSMBW-Files') }
    foreach ($k in $extra.Keys) { $vars[$k] = $extra[$k] }
    foreach ($k in $vars.Keys) { [Environment]::SetEnvironmentVariable($k, $vars[$k], 'Process') }
    $err = Join-Path $Work "$name.err.log"
    $proc = Start-Process (Join-Path $Port_ 'NSMBWCompiled.exe') -WorkingDirectory $Port_ -PassThru `
        -RedirectStandardError $err -RedirectStandardOutput (Join-Path $Work "$name.out.log")
    $start = Get-Date
    # Wait for the title (in whichever process: a restarted one logs to the same file), or a timeout.
    while (((Get-Date) - $start).TotalSeconds -lt $seconds) {
        Start-Sleep 1
        if (Select-String -Path $err -Pattern 'createRoot\(profile=0x6' -Quiet -ErrorAction SilentlyContinue) { break }
        if ($proc.HasExited -and -not (Get-Process NSMBWCompiled -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Port_*" })) { break }
    }
    Get-Process NSMBWCompiled -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Port_*" } | Stop-Process -Force
    foreach ($k in $vars.Keys) { [Environment]::SetEnvironmentVariable($k, $null, 'Process') }
    Start-Sleep 1
    "--- $name"
    Select-String -Path $err -Pattern '\[updater\]|createRoot\(profile=0x6' | ForEach-Object { '  ' + $_.Line }
}

function Show-State {
    $old = @(Get-ChildItem $Port_ -Recurse -Filter '*.old' -Name)
    "  state: PLAYING.txt='$(Get-Content (Join-Path $Port_ 'PLAYING.txt'))'" +
    " marker=$(Test-Path (Join-Path $Port_ 'update_marker.txt'))" +
    " licenses\NEW=$(Test-Path (Join-Path $Port_ 'licenses\NEW_LICENSE.txt'))" +
    " zz_lock='$(Get-Content (Join-Path $Port_ 'zz_lock.txt'))'" +
    " UserData\evil=$(Test-Path (Join-Path $Port_ 'UserData\evil.txt'))" +
    " portable.txt='$(Get-Content (Join-Path $Port_ 'portable.txt'))'" +
    " .old files=$($old.Count)$(if ($old.Count) { ' (' + ($old -join ', ') + ')' })" +
    " update\=$(Test-Path (Join-Path $Port_ 'update'))" +
    " exe+dlls intact=$(@($Files | Where-Object { -not (Test-Path (Join-Path $Port_ $_)) }).Count -eq 0)"
}

try {
    "=== install"
    Reset-Portable
    Launch 'install' @{ NSMBW_UPDATE_PROMPT_TEST = 'download' } 90
    Show-State

    "=== rollback"
    Reset-Portable
    $lock = [IO.File]::Open((Join-Path $Port_ 'zz_lock.txt'), 'Open', 'Read', 'None')
    try { Launch 'rollback' @{ NSMBW_UPDATE_PROMPT_TEST = 'download' } 90 } finally { $lock.Close() }
    Show-State

    "=== crash"
    Reset-Portable
    Launch 'crash1' @{ NSMBW_UPDATE_PROMPT_TEST = 'download'; NSMBW_UPDATE_CRASH_TEST = '5' } 60
    "  after the cut:"; Show-State
    Launch 'crash2' @{} 90
    Show-State
} finally {
    Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue
    Get-Process NSMBWCompiled -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Port_*" } | Stop-Process -Force
}
