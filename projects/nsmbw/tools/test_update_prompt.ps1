# Tests the launcher's update prompt (nsmbw_launcher_update_prompt.cpp) end to end, in a portable
# copy of build_nsmbw (its own UserData\, so the real save, config and skip marker are never
# touched), against fake release files. Each prompt is visible on screen for about 3 s; the
# launcher presses the button itself (NSMBW_UPDATE_PROMPT_TEST) and never opens a browser.
#   powershell -File projects/nsmbw/tools/test_update_prompt.ps1 [-Work <empty scratch dir>]
# Cases: Not now (game starts), Skip (marker written, game starts), the skipped version again (no
# prompt), a newer version than the skipped one with Download (launcher exits, game not loaded).
# Screenshots of each prompt: <Work>\shot_<case>_0.png. Needs the PAL disc in NSMBW-Files\.
param([string]$Work = "")
$ErrorActionPreference = 'Stop'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..\..')
if (-not $Work) { $Work = Join-Path $env:TEMP 'nsmbw_update_prompt_test' }
$B = Join-Path $Root 'build_nsmbw'
# Not $P: PowerShell names ignore case, so $p (the process below) would overwrite it.
$Port = Join-Path $Work 'portable'
if (Test-Path $Port) { Remove-Item $Port -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory $Port -Force | Out-Null
foreach ($f in 'NSMBWCompiled.exe','NSMBWCompiled-P1.dll','SDL3.dll','dxcompiler.dll','dxil.dll','libc++.dll','libpng16.dll',
               'libunwind.dll','libz.dll','webgpu_dawn.dll','dsp_coef.bin','initial_pipeline_cache.db','initial_texture_preload.txt') {
    Copy-Item (Join-Path $B $f) $Port
}
Copy-Item (Join-Path $B 'wii_bootstrap') $Port -Recurse
Set-Content (Join-Path $Port 'portable.txt') '' -Encoding ascii

function Release([string]$tag) {
    $v = $tag.Substring(1)
    $json = @"
{
  "html_url": "https://github.com/ral1009/NSMBWiicompiled/releases/tag/$tag",
  "tag_name": "$tag", "draft": false, "prerelease": false,
  "body": "## Changes\n- **Bold** fix with ``code``\n- Second item\n\nCafé 🍄",
  "assets": [ { "name": "NSMBWCompiled-v$v-abc1234.zip", "size": 286017583,
                "digest": "sha256:faa54adad26ac853bf58b5c2a897f1706f8743d2f4c3e99807523bfdea8f6ba4",
                "browser_download_url": "https://github.com/ral1009/NSMBWiicompiled/releases/download/$tag/x.zip" } ]
}
"@
    $path = Join-Path $Work "fake_$tag.json"; Set-Content $path $json -Encoding utf8; return $path
}

function Run([string]$name, [string]$url, [string]$press, [int]$seconds) {
    $vars = @{ NSMBW_AUTO_PRESS_SELFTEST = '1'; NSMBW_UPDATE_URL = $url; NSMBW_UPDATE_PROMPT_TEST = $press
               NSMBW_SETUP_FOLDER = (Join-Path $Root 'NSMBW-Files') }
    foreach ($k in $vars.Keys) { [Environment]::SetEnvironmentVariable($k, $vars[$k], 'Process') }
    $err = Join-Path $Work "$name.err.log"
    $p = Start-Process (Join-Path $Port 'NSMBWCompiled.exe') -WorkingDirectory $Port -PassThru `
        -RedirectStandardError $err -RedirectStandardOutput (Join-Path $Work "$name.out.log")
    if ($press) {
        Start-Sleep -Milliseconds 1800
        if (-not $p.HasExited) {
            try { & (Join-Path $PSScriptRoot 'burst.ps1') -ProcId $p.Id -OutPrefix (Join-Path $Work "shot_$name") -Count 1 -IntervalMs 10 | Out-Null }
            catch { "  (screenshot failed: $_)" }
        }
    }
    $t = 0; while ($t -lt $seconds -and -not $p.HasExited) { Start-Sleep 1; $t++ }
    $exited = $p.HasExited
    if (-not $exited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
    foreach ($k in $vars.Keys) { [Environment]::SetEnvironmentVariable($k, $null, 'Process') }
    Start-Sleep 1
    "=== $name (launcher exited by itself: $exited)"
    Select-String -Path $err -Pattern '\[updater\]|createRoot\(profile=0x6' | Select-Object -First 6 | ForEach-Object { '  ' + $_.Line }
    $skip = Join-Path $Port 'UserData\update_skipped_version'
    '  skip marker: ' + $(if (Test-Path $skip) { Get-Content $skip } else { '(none)' })
}

$r4 = Release 'v0.4.0'
$r5 = Release 'v0.5.0'
Run 'later'    $r4 'later'    25
Run 'skip'     $r4 'skip'     12
Run 'skipped'  $r4 ''         12
Run 'download' $r5 'download' 12
