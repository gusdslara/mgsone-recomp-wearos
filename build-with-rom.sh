#!/usr/bin/env bash
# Build your own copy of the app with your disc's code already compiled.
#
#   ./build-with-rom.sh [--target phone|watch|all] [--abi arm64-v8a|armeabi-v7a|all]
#                       [--rom FILE]... [--signing FILE] [--jobs N] [--install SERIAL]
#
# Put your Metal Gear Solid (USA v1.0) disc 1 in this folder, as .bin/.cue or
# .chd (disc 2 may be there too: its code is the same). This computer translates
# the game to C, compiles it with the NDK's Clang (-O2) for each ABI and packs it
# into personal/mgsone-wearos-<version>-<phone|watch>[-<abi>]-personal.apk. The
# app then skips "Preparing the game". The disc itself is not in the APK: give it
# to the app as usual.
#
#   --target   which app to build (default: all)
#   --abi      which ABI goes in the APK (default: all, one APK with both)
#   --rom      a disc image elsewhere; repeat it for disc 2
#   --signing  release.properties with storeFile, storePassword, keyAlias and
#              keyPassword; without it the APK gets this computer's debug key
#   --jobs     parallel compiles (default: half the cores)
#   --install  install on that adb serial at the end (adb -s SERIAL install -r)
#
# FOR YOUR OWN USE: the APK holds code from your disc. Never publish it.
set -euo pipefail

root="$(cd "$(dirname "$0")" && pwd)"
ndk_version=28.2.13676358
target=all abi=all signing="" serial="" jobs="" roms=()
die() { echo "error: $*" >&2; exit 1; }
while [[ $# -gt 0 ]]; do
    case "$1" in
        --target|--abi|--rom|--signing|--jobs|--install) [[ $# -ge 2 ]] || die "$1 needs a value" ;;&
        --target) target="$2"; shift 2 ;;
        --abi) abi="$2"; shift 2 ;;
        --rom) roms+=("$(realpath -m "$2")"); shift 2 ;;
        --signing) signing="$(realpath -m "$2")"; shift 2 ;;
        --jobs) jobs="$2"; shift 2 ;;
        --install) serial="$2"; shift 2 ;;
        -h|--help) sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown argument $1 (see --help)" ;;
    esac
done
case "$target" in phone|watch) targets=("$target") ;; all) targets=(phone watch) ;; *) die "--target must be phone, watch or all" ;; esac
case "$abi" in arm64-v8a|armeabi-v7a) abis="$abi" ;; all) abis=arm64-v8a,armeabi-v7a ;; *) die "--abi must be arm64-v8a, armeabi-v7a or all" ;; esac
[[ -z "$signing" || -f "$signing" ]] || die "--signing: $signing not found"
[[ -z "$jobs" || "$jobs" =~ ^[1-9][0-9]*$ ]] || die "--jobs must be a number"
[[ -n "$jobs" ]] || { jobs=$(( $(nproc) / 2 )); (( jobs > 0 )) || jobs=1; }

# Everything the build needs, all at once.
missing=()
need() { missing+=("$1"); }
command -v python3 > /dev/null || need "python3"
command -v c++ > /dev/null || need "a C++20 compiler for this computer (g++ or clang++)"
java="${JAVA_HOME:+$JAVA_HOME/bin/}java"
java_version="$("$java" -version 2>&1 | sed -n 's/.*version "\([0-9]*\).*/\1/p' | head -1 || true)"
[[ "$java_version" =~ ^[0-9]+$ && "$java_version" -ge 17 ]] || need "a JDK 17 or newer (set JAVA_HOME)"
sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
if [[ -z "$sdk" ]]; then
    for guess in "$HOME/Android/Sdk" "$HOME/Library/Android/sdk"; do [[ -d "$guess" ]] && { sdk="$guess"; break; }; done
fi
if [[ -z "$sdk" || ! -d "$sdk" ]]; then
    need "the Android SDK (set ANDROID_HOME)"
else
    [[ -f "$sdk/ndk/$ndk_version/source.properties" ]] || need "the NDK: sdkmanager 'ndk;$ndk_version'"
    [[ -x "$sdk/cmake/3.22.1/bin/cmake" ]] || need "CMake: sdkmanager 'cmake;3.22.1'"
    [[ -d "$sdk/platforms/android-34" ]] || need "the platform: sdkmanager 'platforms;android-34'"
fi
[[ -f "$root/externals/libchdr/CMakeLists.txt" ]] || need "the submodules: git submodule update --init --recursive"
if [[ -n "$serial" ]]; then
    adb="$sdk/platform-tools/adb"
    [[ -x "$adb" ]] || need "adb: sdkmanager 'platform-tools'"
fi
if [[ ${#missing[@]} -gt 0 ]]; then
    echo "error: this computer is missing:" >&2
    printf '  - %s\n' "${missing[@]}" >&2
    exit 1
fi
export ANDROID_HOME="$sdk"
unset ANDROID_SDK_ROOT
cmake="$sdk/cmake/3.22.1/bin/cmake"
ninja="$sdk/cmake/3.22.1/bin/ninja"

step() { printf '\n== %s\n' "$*"; }
quiet() { # LOG COMMAND...: the output only when it fails
    local log="$1"; shift
    "$@" > "$log" 2>&1 || { tail -40 "$log" >&2; die "failed; full output in $log"; }
}
work="$root/build-rom"
host="$work/host"
mkdir -p "$work"

chd_args=()
if printf '%s\n' "${roms[@]:-}" | grep -qi '\.chd$' || { [[ ${#roms[@]} -eq 0 ]] && compgen -G "$root/*.[cC][hH][dD]" > /dev/null; }; then
    step "CHD reader"
    quiet "$work/chd-configure.log" "$cmake" -S "$root/scripts/chd2bin" -B "$work/chd" -G Ninja -DCMAKE_MAKE_PROGRAM="$ninja" -DCMAKE_BUILD_TYPE=Release
    quiet "$work/chd-build.log" "$cmake" --build "$work/chd" -j "$jobs" --target chd2bin
    chd_args=(--chd2bin "$work/chd/chd2bin")
fi
step "Checking your disc"
discs="$(python3 "$root/scripts/find_rom.py" --work "$work/discs" "${chd_args[@]}" "${roms[@]}")"
echo "$discs"
disc1="$(sed -n 's/^disc1=//p' <<< "$discs")"

step "Building the translator"
quiet "$work/host-configure.log" "$cmake" -S "$root/engine" -B "$host" -G Ninja -DCMAKE_MAKE_PROGRAM="$ninja" -DCMAKE_BUILD_TYPE=Release \
    -DPS1RECOMP_BUILD_RUNTIME=OFF -DPS1RECOMP_BUILD_TESTS=OFF
quiet "$work/host-build.log" "$cmake" --build "$host" -j "$jobs" --target mgsPrepare ps1Recomp

step "Translating the game to C"
data="$work/translation"
rm -rf "$data"
mkdir -p "$data"
if [[ "${MGS_ACCEPT_UNVERIFIED_OVERLAYS:-}" == 1 ]]; then
    # Tests with a synthetic disc (scripts/tests): the same steps without the
    # check of the stage code's digests.
    exe="$data/SLUS_005.94"
    python3 - "$root/scripts" "$disc1" "$exe" << 'PY'
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import find_rom
disc = find_rom.Image(find_rom.cue_image(Path(sys.argv[2])))
Path(sys.argv[3]).write_bytes(disc.read(*disc.root['SLUS_005.94']))
PY
    quiet "$work/translate.log" "$host/mgsByo/mgsPrepare" native --cue "$disc1" --exe "$exe" --data-dir "$data" --campaign --accept-unverified-overlays
    mkdir -p "$data/translation"
    quiet "$work/translate.log" "$host/ps1Recomp/ps1Recomp" "$data/mgs.usa.native.toml" "$data/translation/recompiled_out.c"
    quiet "$work/translate.log" "$host/mgsByo/mgsPrepare" bridges --directory "$data/translation" --executable "$exe" --overlay-dir "$data/overlays/usa"
else
    quiet "$work/translate.log" "$host/mgsByo/mgsPrepare" translate --cue "$disc1" --work-dir "$data"
fi
# What the app compares with the disc it is given: translationIdentity() in
# engine/mgsByo/src/pipeline.cpp.
translator="$(sed -n 's/.*MGS_BYO_TRANSLATOR_ID "\([0-9a-f]*\)".*/\1/p' "$host/mgsByo/generated/mgsbyo/translator_id.h")"
exe_sha="$(python3 -c "import sys; sys.path.insert(0, '$root/scripts'); import find_rom; print(find_rom.EXE_SHA256)")"
echo "exe=$exe_sha campaign=1 translator=$translator" > "$data/translation/identity.txt"
rm -rf "$data/overlays" "$data/SLUS_005.94"
echo "$(find "$data/translation" -name '*.c' | wc -l) C files, $(du -sh "$data/translation" | cut -f1)"

version="$(sed -n 's/.*versionName "\([^"]*\)".*/\1/p' "$root/android/wear/build.gradle")"
mkdir -p "$root/personal"
declare -A module=([phone]=phone [watch]=wear)
built=()
for t in "${targets[@]}"; do
    step "Compiling the $t app for $abis (the game's code takes a while)"
    gradle=("$root/android/gradlew" -p "$root/android" --no-daemon --console=plain
        "-Pmgs.personal=$data/translation" "-Pmgs.abis=$abis" "-Pmgs.compileJobs=$jobs" ":${module[$t]}:assembleRelease")
    [[ -z "$signing" ]] || gradle+=("-Pmgs.signing=$signing")
    quiet "$work/gradle-$t.log" "${gradle[@]}"
    apk="$root/personal/mgsone-wearos-$version-$t$([[ "$abi" == all ]] || echo "-$abi")-personal.apk"
    cp "$root/android/${module[$t]}/build/outputs/apk/release/${module[$t]}-release.apk" "$apk"
    # A public build must never pick this one up by mistake.
    rm -f "$root/android/${module[$t]}/build/outputs/apk/release/${module[$t]}-release.apk"
    unzip -l "$apk" 'lib/*/libmgsgame.so' > /dev/null || die "$apk has no game code"
    if "$root/scripts/check-no-game-data.sh" "$apk" > /dev/null; then die "$apk is not marked as a personal build"; fi
    echo "$apk ($(du -h "$apk" | cut -f1))"
    built+=("$apk")
done

if [[ -n "$serial" ]]; then
    step "Installing on $serial"
    kind=phone
    [[ "$("$adb" -s "$serial" shell getprop ro.build.characteristics)" == *watch* ]] && kind=watch
    apk=""
    for candidate in "${built[@]}"; do [[ "$(basename "$candidate")" == *"-$kind-"* ]] && apk="$candidate"; done
    [[ -n "$apk" ]] || die "$serial is a $kind and no $kind app was built (use --target $kind)"
    "$adb" -s "$serial" install -r "$apk" ||
        die "not installed. If it says INSTALL_FAILED_UPDATE_INCOMPATIBLE, the installed app has another signature: uninstall it first (that deletes its saves and disc) or pass --signing"
fi
echo
echo "For your own use only: these APKs hold code from your disc. Do not publish them."
