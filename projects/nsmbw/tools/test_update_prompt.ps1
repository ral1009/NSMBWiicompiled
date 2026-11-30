# Tests the launcher's update prompt and download (nsmbw_launcher_update_prompt.cpp) end to end, in
# a portable copy of build_nsmbw (its own UserData\ and update\, so the real save, config and skip
# marker are never touched), against fake releases served by update_test_server.py on 127.0.0.1.
# Each dialog is visible on screen for a few seconds; the launcher presses the buttons itself
# (NSMBW_UPDATE_PROMPT_TEST, NSMBW_UPDATE_CANCEL_TEST) and never opens a browser or Explorer.
#   powershell -File projects/nsmbw/tools/test_update_prompt.ps1 [-Work <scratch dir>] [-Port 8766]
# Cases:
#   later     Not now: the game starts
#   skip      Skip: marker written, the game starts
#   skipped   the skipped version again: no prompt
#   download  a newer version, Download: progress dialog, verified download; it is random bytes, not
#             a zip, so the install refuses it, the game starts and update\ is gone at the next start
#             (the install itself: test_update_install.ps1)
#   cancel    Download, then Cancel at 3 s: no file left, the game starts
#   fail      Download from a 404: logged, the game starts
# Screenshots: <Work>\shot_<case>_<n>.png. Needs the PAL disc in NSMBW-Files\ and Python.
param([string]$Work = "", [int]$Port = 8766)
$ErrorActionPreference = 'Stop'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..\..')
if (-not $Work) { $Work = Join-Path $env:TEMP 'nsmbw_update_prompt_test' }
New-Item -ItemType Directory $Work -Force | Out-Null
$B = Join-Path $Root 'build_nsmbw'
# Not $P: PowerShell names ignore case, so $p (the process below) would overwrite it.
$Port_ = Join-Path $Work 'portable'
if (Test-Path $Port_) { Remove-Item $Port_ -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory $Port_ -Force | Out-Null
foreach ($f in 'NSMBWCompiled.exe','NSMBWCompiled-P1.dll','SDL3.dll','dxcompiler.dll','dxil.dll','libc++.dll','libpng16.dll',
               'libunwind.dll','libz.dll','webgpu_dawn.dll','dsp_coef.bin','initial_pipeline_cache.db','initial_texture_preload.txt') {
    Copy-Item (Join-Path $B $f) $Port_
}
Copy-Item (Join-Path $B 'wii_bootstrap') $Port_ -Recurse
Set-Content (Join-Path $Port_ 'portable.txt') '' -Encoding ascii

# A 40 MB stand-in for the release zip (random bytes, so unpacking it fails), and its server.
$payload = Join-Path $Work 'payload.zip'
$bytes = New-Object byte[] (40MB); (New-Object Random 7).NextBytes($bytes); [IO.File]::WriteAllBytes($payload, $bytes)
$sha = (Get-FileHash $payload -Algorithm SHA256).Hash.ToLower()
$server = Start-Process python -ArgumentList @('-I', (Join-Path $PSScriptRoot 'update_test_server.py'), $Port, $payload) -PassThru -WindowStyle Hidden
Start-Sleep 2

function Release([string]$tag, [string]$mode) {
    $v = $tag.Substring(1)
    $json = @"
{
  "html_url": "https://github.com/ral1009/NSMBWiicompiled/releases/tag/$tag",
  "tag_name": "$tag", "draft": false, "prerelease": false,
  "body": "## Changes\n- **Bold** fix with ``code``\n- Second item\n\nCafé 🍄",
  "assets": [ { "name": "NSMBWCompiled-v$v-abc1234.zip", "size": $($bytes.Length), "digest": "sha256:$sha",
                "browser_download_url": "http://127.0.0.1:$Port/$mode/NSMBWCompiled-v$v-abc1234.zip" } ]
}
"@
    $path = Join-Path $Work "fake_${tag}_$mode.json"; Set-Content $path $json -Encoding utf8; return $path
}

function Run([string]$name, [string]$url, [hashtable]$extra, [int[]]$shotsAtMs, [int]$seconds) {
    $vars = @{ NSMBW_AUTO_PRESS_SELFTEST = '1'; NSMBW_UPDATE_URL = $url; NSMBW_SETUP_FOLDER = (Join-Path $Root 'NSMBW-Files') }
    foreach ($k in $extra.Keys) { $vars[$k] = $extra[$k] }
    foreach ($k in $vars.Keys) { [Environment]::SetEnvironmentVariable($k, $vars[$k], 'Process') }
    $err = Join-Path $Work "$name.err.log"
    $start = Get-Date
    $p = Start-Process (Join-Path $Port_ 'NSMBWCompiled.exe') -WorkingDirectory $Port_ -PassThru `
        -RedirectStandardError $err -RedirectStandardOutput (Join-Path $Work "$name.out.log")
    $n = 0
    foreach ($ms in $shotsAtMs) {
        $wait = $ms - ((Get-Date) - $start).TotalMilliseconds
        if ($wait -gt 0) { Start-Sleep -Milliseconds $wait }
        if (-not $p.HasExited) {
            try { & (Join-Path $PSScriptRoot 'burst.ps1') -ProcId $p.Id -OutPrefix (Join-Path $Work "shot_${name}_$n") -Count 1 -IntervalMs 10 | Out-Null }
            catch { "  (screenshot failed: $_)" }
        }
        $n++
    }
    while (((Get-Date) - $start).TotalSeconds -lt $seconds -and -not $p.HasExited) { Start-Sleep -Milliseconds 500 }
    $exited = $p.HasExited
    if (-not $exited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
    foreach ($k in $vars.Keys) { [Environment]::SetEnvironmentVariable($k, $null, 'Process') }
    Start-Sleep 1
    "=== $name (launcher exited by itself: $exited)"
    Select-String -Path $err -Pattern '\[updater\]|createRoot\(profile=0x6' | Select-Object -First 7 | ForEach-Object { '  ' + $_.Line }
    $skip = Join-Path $Port_ 'UserData\update_skipped_version'
    '  skip marker: ' + $(if (Test-Path $skip) { Get-Content $skip } else { '(none)' })
    $upd = Join-Path $Port_ 'update'
    '  update\: ' + $(if (Test-Path $upd) { ((Get-ChildItem $upd | ForEach-Object { "$($_.Name) ($($_.Length) bytes)" }) -join ', ') } else { '(no folder)' })
}

try {
    $r4 = Release 'v0.4.0' 'ok'
    Run 'later'    $r4 @{ NSMBW_UPDATE_PROMPT_TEST = 'later' } @(1800) 25
    Run 'skip'     $r4 @{ NSMBW_UPDATE_PROMPT_TEST = 'skip' } @(1800) 12
    Run 'skipped'  $r4 @{} @() 12
    Run 'download' (Release 'v0.5.0' 'slow') @{ NSMBW_UPDATE_PROMPT_TEST = 'download' } @(1800, 7000) 30
    Remove-Item (Join-Path $Port_ 'update') -Recurse -Force -Confirm:$false -ErrorAction SilentlyContinue
    Run 'cancel'   (Release 'v0.5.0' 'slow') @{ NSMBW_UPDATE_PROMPT_TEST = 'download'; NSMBW_UPDATE_CANCEL_TEST = '3000' } @() 25
    Run 'fail'     (Release 'v0.5.0' 'missing') @{ NSMBW_UPDATE_PROMPT_TEST = 'download' } @() 25
    "payload sha256 $sha"
} finally {
    Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue
}
