#!/usr/bin/env bash
# Private USA Rev 2 native Linux build.
# Place beside runtime/, translator/, projects/ and aurora-main/.
set -Eeuo pipefail

fail() { printf '\nERROR: %s\n' "$*" >&2; exit 1; }
info() { printf '\n==> %s\n' "$*"; }
usage() {
    cat <<'HELP'
Usage: bash build_nsmbw_linux.sh [--isa v2|v3|both] [--reuse-translated] [--use-installed-tools] [--no-launch] [WBFS-or-ISO-or-RVZ-or-DATA-directory]
Without --isa, prompts for the CPU target; without a path, prompts for the disc.
  v2: non-AVX2 compatibility (default); v3: AVX2/FMA; both: separate builds.
  --reuse-translated: reuse existing E2 generated files. Only for runtime/build
    changes that do not affect translation, native hook contracts or address maps.
    The same game-code inputs are checked, but generated-code freshness is your responsibility.
  --no-launch: finish after building and inspecting outputs.
  --use-installed-tools: use the configured compiler and libraries without apt or sudo.
Requires Ubuntu/Debian amd64, internet for uncached dependencies, and your own SMNE01 revision 2 dump.
Optional environment variables:
  NSMBW_BUILD_JOBS=1          C++ compile jobs (default 1, low memory)
  NSMBW_TRANSLATE_THREADS=2   PowerPC translation threads (default 2)
  NSMBW_DISABLE_UDEV=1        Workaround ONLY if SDL UDEV initialization fails
  NSMBW_ALLOW_CROSS_ISA=1    Permit a v3 build on a v2 host (no v3 launch/ldd -r)
  NSMBW_OFFLINE_CMAKE_CACHE  Optional trusted local CMake initial-cache file
  NSMBW_OFFLINE_NODTOOL_DIR  Directory with pinned nodtool and nodtool-LICENSE
No game files are downloaded, no GitHub writes, and no release packaging.
HELP
}
isa= input= reuse=0 no_launch=0 use_installed_tools=0
while (( $# )); do
    case "$1" in
        -h|--help) usage; exit 0 ;;
        --isa) (( $# >= 2 )) || fail '--isa requires v2, v3 or both'; isa=$2; shift ;;
        --reuse-translated) reuse=1 ;;
        --use-installed-tools) use_installed_tools=1 ;;
        --no-launch) no_launch=1 ;;
        --) shift; (( $# == 1 )) && [[ -z $input ]] || fail 'Expected one disc path'; input=$1; break ;;
        -*) fail "Unknown option: $1" ;;
        *) [[ -z $input ]] || fail 'Pass at most one disc path.'; input=$1 ;;
    esac
    shift
done
if [[ -n $isa && $isa != v2 && $isa != v3 && $isa != both ]]; then fail 'ISA must be v2, v3 or both.'; fi
[[ $(uname -s) == Linux && $(uname -m) == x86_64 ]] || fail 'Native Linux x86-64 is required.'
(( EUID != 0 )) || fail 'Run as your regular user, not sudo. Only apt will use sudo.'
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
cd "$root"
[[ -f runtime/CMakeLists.txt && -f projects/nsmbw/tools/build_from_disc_linux.py && -d translator/src/Translator.Cli && -d aurora-main ]] || fail 'Put this script in the repository root.'
grep -q -- '--experimental-e2' projects/nsmbw/tools/build_from_disc_linux.py || fail 'This script requires the E2 candidate build driver.'

if [[ -z $isa ]]; then
    printf '\nSelect CPU target:\n  1) x86-64-v2 (non-AVX2, compatibility)\n  2) x86-64-v3 (AVX2/FMA)\n  3) Both (separate build folders)\nChoice [1]: '
    IFS= read -r choice || fail 'No CPU target entered.'
    case "$choice" in ''|1|v2) isa=v2;; 2|v3) isa=v3;; 3|both) isa=both;; *) fail 'Choose 1, 2 or 3.';; esac
fi
case "$isa" in both) targets=(v2 v3);; *) targets=("$isa");; esac
if [[ -z $input ]]; then
    printf 'Enter the path to your USA Rev 2 WBFS, ISO, RVZ or extracted DATA directory: '
    IFS= read -r input || fail 'No path entered.'
fi
# Prefer a literal existing path; otherwise strip drag-and-drop whitespace and
# matching outer quotes. Never evaluate shell commands or expand substitutions.
input=$(python3 - "$input" <<'PY_PATH'
import os, shlex, sys
raw = sys.argv[1]
if os.path.exists(raw):
    print(os.path.realpath(raw)); sys.exit(0)
trimmed = raw.strip()
choices = [trimmed]
if len(trimmed) >= 2 and trimmed[0] == trimmed[-1] and trimmed[0] in "\"'":
    choices.append(trimmed[1:-1])
try:
    words = shlex.split(trimmed)
    if len(words) == 1: choices.append(words[0])
except ValueError:
    pass
for path in choices:
    path = os.path.expanduser(path)
    if os.path.exists(path):
        print(os.path.realpath(path)); sys.exit(0)
sys.exit('Cannot read disc path: ' + raw)
PY_PATH
) || fail 'Enter an existing file or directory (drag-and-drop paths are supported).'
if [[ -d $input ]]; then
    kind=directory
elif [[ -f $input && -r $input ]]; then
    case "${input,,}" in
        *.wbfs) kind=wbfs; [[ $(head -c 4 -- "$input") == WBFS ]] || fail 'Invalid WBFS header.';;
        *.iso) kind=iso;;
        *.rvz) kind=rvz; [[ $(od -An -tx1 -N4 -- "$input" | tr -d " \n") == 52565a01 ]] || fail 'Invalid RVZ header.';;
        *) fail 'Expected WBFS, ISO, RVZ or extracted DATA directory (extract any .7z archive first).';;
    esac
else fail "Cannot read disc input: $input"; fi

jobs=${NSMBW_BUILD_JOBS:-1}
threads=${NSMBW_TRANSLATE_THREADS:-2}
[[ $jobs =~ ^[1-9][0-9]*$ && $threads =~ ^[1-9][0-9]*$ ]] || fail 'Job and thread counts must be positive integers.'
[[ ${NSMBW_DISABLE_UDEV:-0} =~ ^[01]$ ]] || fail 'NSMBW_DISABLE_UDEV must be 0 or 1.'
# x86-64-v2 requires these features; AVX and AVX2 are NOT required.
flags=$(awk -F: '/^flags[[:space:]]*:/ { print $2; exit }' /proc/cpuinfo)
for flag in pni ssse3 sse4_1 sse4_2 popcnt cx16 lahf_lm; do
    [[ " $flags " == *" $flag "* ]] || fail "CPU lacks x86-64-v2 feature: $flag"
done

[[ ${NSMBW_ALLOW_CROSS_ISA:-0} =~ ^[01]$ ]] || fail 'NSMBW_ALLOW_CROSS_ISA must be 0 or 1.'
v3_ok=1
missing_v3=()
for flag in avx avx2 fma bmi1 bmi2 f16c movbe abm xsave; do
    if [[ " $flags " != *" $flag "* ]]; then missing_v3+=("$flag"); fi
done
if (( ${#missing_v3[@]} )); then v3_ok=0; fi
if [[ $isa != v2 ]] && (( !v3_ok )); then
    [[ ${NSMBW_ALLOW_CROSS_ISA:-0} == 1 ]] || fail "CPU lacks v3 features: ${missing_v3[*]}. Choose v2 or explicitly set NSMBW_ALLOW_CROSS_ISA=1 to build for another machine."
    printf 'WARNING: v3 cross-target build; v3 launch and runtime relocation checks will be skipped on this host.\n'
fi

umask 077
localdir="$root/.nsmbw-local"
mkdir -p "$localdir/logs" "$localdir/tools" "$localdir/discs"
log="$localdir/logs/build-$isa-$(date +%Y%m%d-%H%M%S)-$$.log"
exec > >(tee -a "$log") 2>&1
trap 'rc=$?; if (( rc != 0 )); then printf "\nBuild stopped (exit %s). Log: %s\n" "$rc" "$log" >&2; fi' EXIT
trap 'printf "Failed at script line %s.\n" "$LINENO" >&2' ERR
info "E2 experimental build, ISA $isa, jobs=$jobs, translation threads=$threads"
printf 'Disc: %s\nBuild log: %s\n' "$input" "$log"
avail=$(df -Pk "$root" | awk 'END {print $4}')
if [[ $avail =~ ^[0-9]+$ ]] && (( avail < 10*1024*1024 )); then
    echo 'WARNING: Less than 10 GiB free. Translation and compilation may exhaust disk space.'
fi

# Install only missing distro packages. Do not run the actual build as root.
if (( !use_installed_tools )); then
    info 'Checking Ubuntu/Debian build dependencies'
    command -v apt-get >/dev/null && command -v dpkg-query >/dev/null || fail 'This dependency installer is for Ubuntu/Debian.'
    packages=(clang lld cmake ninja-build pkg-config python3 git curl ca-certificates unzip tar gzip file binutils
        build-essential libstdc++6 libgcc-s1 libssl-dev zlib1g-dev
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev
        libxss-dev libxtst-dev libwayland-dev wayland-protocols libxkbcommon-dev
        libegl-dev libgl-dev libasound2-dev libpulse-dev libudev-dev libdbus-1-dev
        libfreetype-dev libpng-dev libvulkan-dev mesa-vulkan-drivers vulkan-tools)
    missing=()
    for pkg in "${packages[@]}"; do
        if [[ $(dpkg-query -W -f='${Status}' "$pkg" 2>/dev/null || :) != 'install ok installed' ]]; then
            missing+=("$pkg")
        fi
    done
    if (( ${#missing[@]} )); then
        printf 'Missing packages: %s\n' "${missing[*]}"
        printf 'Install missing packages using sudo apt-get? [Y/n] '
        IFS= read -r answer || fail 'Dependency installation was not approved.'
        [[ ${answer,,} == y || ${answer,,} == yes || -z $answer ]] || fail 'Install the missing packages and rerun.'
        command -v sudo >/dev/null || fail 'sudo is unavailable; install the missing packages manually.'
        sudo apt-get update
        sudo apt-get install -y "${missing[@]}"
    fi
fi
for tool in clang clang++ ld.lld cmake ninja python3 git curl tar sha256sum sha512sum file readelf ldd; do
    command -v "$tool" >/dev/null || fail "Missing executable: $tool"
done
python3 - "$(cmake --version | head -n 1)" <<'PY'
import re, sys
m = re.search(r'(\d+)\.(\d+)', sys.argv[1])
if not m or tuple(map(int, m.groups())) < (3, 25):
    sys.exit('CMake 3.25 or newer required; install a newer supported CMake and rerun.')
PY
clang --version
cmake --version

# Pinned SDK archive and SHA-512.
if (( !reuse )); then
info 'Checking .NET 8 SDK'
export DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_CLI_USE_MSBUILD_SERVER=0
sdk=8.0.428
sdkdir="$localdir/tools/dotnet-$sdk"
if ! command -v dotnet >/dev/null || [[ $(dotnet --version 2>/dev/null || :) != 8.0.* ]]; then
    if [[ ! -x "$sdkdir/dotnet" ]]; then
        sdkarchive="$localdir/tools/dotnet-sdk-$sdk-linux-x64.tar.gz"
        sdksha=33212bb99a2bf003973d41106c7e8fe94208a12958ff601d4a476be379403c85a7dc9183a6ec64dfb44ded7102965be09f35add1758e68e9251bae7891d7b7bf
        if [[ ! -f $sdkarchive ]] || ! printf '%s  %s\n' "$sdksha" "$sdkarchive" | sha512sum -c --status; then
            curl --fail --location --retry 3 --output "$sdkarchive.tmp" "https://builds.dotnet.microsoft.com/dotnet/Sdk/$sdk/dotnet-sdk-$sdk-linux-x64.tar.gz"
            printf '%s  %s\n' "$sdksha" "$sdkarchive.tmp" | sha512sum -c
            mv -- "$sdkarchive.tmp" "$sdkarchive"
        fi
        sdktmp=$(mktemp -d "$localdir/tools/dotnet-unpack.XXXXXX")
        tar -xzf "$sdkarchive" -C "$sdktmp"
        [[ -x "$sdktmp/dotnet" ]] || fail 'SDK archive did not contain dotnet.'
        [[ ! -e $sdkdir ]] || fail "Incomplete SDK directory exists: $sdkdir. Move it aside and retry."
        mv -- "$sdktmp" "$sdkdir"
    fi
    export DOTNET_ROOT="$sdkdir"
    export PATH="$sdkdir:$PATH"
fi
[[ $(dotnet --version) == 8.0.* ]] || fail 'Could not activate .NET 8 SDK.'
dotnet --info
fi

info 'Obtaining the pinned community address map'
map="$root/NSMBW-Maps/address-map.txt"
mapblob=e93c976f9d99ee213f64d2f271aa28d7579fccac
mkdir -p "$(dirname -- "$map")"
if [[ ! -e $map ]]; then
    curl --fail --location --retry 3 --output "$map.tmp" 'https://raw.githubusercontent.com/NSMBW-Community/NSMBW-Maps/e681c0654b4965cd32847274347efbe2fe34c6b4/address-map.txt'
    [[ $(git hash-object -- "$map.tmp") == "$mapblob" ]] || fail 'Address map download does not match the pinned blob.'
    mv -- "$map.tmp" "$map"
fi
[[ $(git hash-object -- "$map") == "$mapblob" ]] || fail 'Existing address-map.txt differs from the pinned blob. It has not been overwritten; move it aside and rerun.'

if [[ $kind != directory ]]; then
info 'Obtaining the project-pinned nodtool disc extractor'
# Reuse the pinned URL/hash/license verification, not a new extractor.
noddir="$localdir/tools/nodtool"
mkdir -p "$noddir"
nodsha=ee8345c004248eb82a86dd0c6068e0fcf3dc75baf68d18fe949bf4589822f5a5
if [[ ! -x "$noddir/nodtool" || ! -f "$noddir/nodtool-LICENSE" ]] || ! printf '%s  %s\n' "$nodsha" "$noddir/nodtool" | sha256sum -c --status; then
    cmake "-DOUT=$noddir" -P "$root/projects/nsmbw/linux/fetch_nodtool.cmake"
fi
printf '%s  %s\n' "$nodsha" "$noddir/nodtool" | sha256sum -c

fi

info 'Validating disc data (reuse cached extraction if present)'
validate_disc() {
    python3 - "$root" "$1" <<'PY'
from pathlib import Path
import sys
sys.path.insert(0, str(Path(sys.argv[1]) / 'projects/nsmbw/tools'))
from build_from_disc_linux import disc_root
print(disc_root(Path(sys.argv[2]), 'E2'))
PY
}
if [[ $kind == directory ]]; then
    data=$(validate_disc "$input") || fail 'Invalid E2 DATA directory.'
else
    image_sha=$(sha256sum < "$input")
    image_sha=${image_sha%% *}
    printf 'Disc image SHA-256: %s\n' "$image_sha"
    extract="$localdir/discs/$image_sha"
    if [[ -d $extract ]]; then
        data=$(validate_disc "$extract") || fail "Cached extraction is invalid. Move aside $extract and retry."
        echo 'Reusing existing validated disc extraction.'
    else
        staging=$(mktemp -d "$localdir/discs/extract.XXXXXX")
        "$noddir/nodtool" extract -q "$input" "$staging"
        validate_disc "$staging" >/dev/null || fail "Not a valid SMNE01 Rev 2 extraction; partial files retained at $staging"
        mv -- "$staging" "$extract"
        data=$(validate_disc "$extract")
    fi
fi
printf 'Validated E2 DATA: %s\n' "$data"

if (( reuse )); then
    info 'Reusing generated E2 translation (runtime-only rebuild)'
    gen="$root/generated_nsmbw-E2-candidate"
    for rel in UNVERIFIED_CANDIDATE.txt build_shards/shards.cmake generated/RuntimeConfig.h data_sections_init.cpp guest_symbol_table.cpp; do
        [[ -s "$gen/$rel" ]] || fail "Missing $gen/$rel; rerun without --reuse-translated."
    done
    # Refuse reuse if the imported DOL or RELs are missing or differ. The existing
    # driver compares the five game-code files against the selected disc data.
    for name in main.dol d_profileNP.rel d_basesNP.rel d_enemiesNP.rel d_en_bossNP.rel function_map.candidate.txt; do
        [[ -s "$root/NSMBW-Versions/E2/$name" ]] || fail "Missing prior E2 code/map: $name; retranslate."
    done
    python3 projects/nsmbw/tools/build_from_disc_linux.py "$data" --version E2 --import-only
    python3 projects/nsmbw/tools/gen_version_tables.py E2 --candidate-map
    echo 'Reusing translation explicitly; regenerate if translator, hook ABI, manifests, or mappings changed.'
else
    info 'Translating the main DOL and all four RELs (once for either CPU target)'
    python3 projects/nsmbw/tools/build_from_disc_linux.py "$data" \
        --version E2 --experimental-e2 --translate-only --isa v2 --threads "$threads"
fi

# Select the PIC vendor SDL3 configuration both here and in the Linux build helper.
extra=(-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld -DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=lld
       -DAURORA_SDL3_PROVIDER=vendor -DAURORA_SDL3_LINKAGE=static
       -DAURORA_SDL3_VERSION=3.4.4 -DCMAKE_POSITION_INDEPENDENT_CODE=ON)
if [[ -n ${NSMBW_OFFLINE_CMAKE_CACHE:-} ]]; then
    [[ -f $NSMBW_OFFLINE_CMAKE_CACHE ]] || fail 'NSMBW_OFFLINE_CMAKE_CACHE must name a trusted local file.'
    extra+=(-C "$(realpath -- "$NSMBW_OFFLINE_CMAKE_CACHE")")
fi
if [[ ${NSMBW_DISABLE_UDEV:-0} == 1 ]]; then extra+=('-DSDL_LIBUDEV=OFF'); else extra+=('-DSDL_LIBUDEV=ON'); fi
export CMAKE_BUILD_PARALLEL_LEVEL="$jobs"
savedir="$localdir/test-data"
mkdir -p "$savedir"
for target in "${targets[@]}"; do
    info "Building native Linux x86-64-$target"
    build="$root/build-linux-nsmbw-E2-candidate-$target"
    mkdir -p "$build"
    if [[ -e "$build/NSMBWCompiled" && ! -e "$build/NSMBW_EXPERIMENTAL_E2.txt" ]]; then
        fail "Existing non-experimental build found in $build; move it aside before proceeding."
    fi
    bash projects/nsmbw/tools/build_nsmbw_linux.sh "$build" \
        -DNSMBW_GAME_VERSION=E2 -DNSMBW_EXPERIMENTAL_E2=ON -DMKW_HOST_ISA="$target" \
        -DMKW_TRANSLATED_COMPILE_JOBS="$jobs" "${extra[@]}"
    launcher="$build/NSMBWCompiled"
    if [[ $target == v2 ]]; then game="$build/NSMBWCompiled-E2-compat.so"; else game="$build/NSMBWCompiled-E2.so"; fi
    [[ -x $launcher && -f $game && -f "$build/NSMBW_EXPERIMENTAL_E2.txt" ]] || fail 'Expected E2 outputs or experimental marker missing.'
    file "$launcher" "$game"
    readelf -h "$launcher" "$game"
    if [[ $target == v2 ]] || (( v3_ok )); then
        for binary in "$launcher" "$game"; do
            deps=$(ldd -r "$binary" 2>&1) || { printf '%s\n' "$deps"; fail "ldd failed: $binary"; }
            printf '%s\n' "$deps"
            if grep -Eiq 'not found|undefined symbol' <<< "$deps"; then fail "Missing runtime dependencies/symbols: $binary"; fi
        done
    else
        echo 'v3 built for another CPU: ELF headers inspected; ldd -r and launch not tested.'
    fi
    info "BUILD COMPLETE — experimental USA Rev 2, x86-64-$target"
    printf 'Launcher: %s\nGame library: %s\nBuild log: %s\n' "$launcher" "$game" "$log"
    printf 'Launch command (extracted disc, isolated save directory):\n'
    printf 'XDG_DATA_HOME=%q %q --disc %q\n' "$savedir" "$launcher" "$data"
done
if (( no_launch )); then exit 0; fi
if [[ $isa == both && $v3_ok == 1 ]]; then
    printf '\nLaunch [1=v2, 2=v3, Enter=skip]: '
    IFS= read -r answer || exit 0
    case "$answer" in 1) launch_target=v2;; 2) launch_target=v3;; *) exit 0;; esac
else
    if [[ $isa == v3 && $v3_ok == 0 ]]; then exit 0; fi
    launch_target=${targets[0]}
    printf '\nLaunch the game now (x86-64-%s)? [y/N] ' "$launch_target"
    IFS= read -r answer || exit 0
    [[ ${answer,,} == y || ${answer,,} == yes ]] || exit 0
fi
build="$root/build-linux-nsmbw-E2-candidate-$launch_target"
cd "$build"
XDG_DATA_HOME="$savedir" "$build/NSMBWCompiled" --disc "$data"
