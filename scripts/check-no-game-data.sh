#!/usr/bin/env bash
# Refuses a package that carries anything of the game: disc images, files from
# a disc, or translated game code, and every personal build (./build-with-rom.sh).
#
#   scripts/check-no-game-data.sh PACKAGE [PACKAGE...]   (.apk, .zip, .tar.gz, folder)
set -euo pipefail

[[ $# -gt 0 ]] || { echo "usage: $0 PACKAGE [PACKAGE...]" >&2; exit 2; }
status=0
for package in "$@"; do
    work="$(mktemp -d)"
    trap 'rm -rf "$work"' EXIT
    case "$package" in
        *.apk|*.zip) unzip -qq -o "$package" -d "$work" ;;
        *.tar.gz|*.tgz) tar -xzf "$package" -C "$work" ;;
        *) [[ -d "$package" ]] || { echo "$package: not a package" >&2; exit 2; }; cp -a "$package/." "$work/" ;;
    esac
    problems=()
    while IFS= read -r file; do problems+=("disc data: ${file#"$work"/}"); done < <(
        find "$work" -type f \( -iname '*.bin' -o -iname '*.cue' -o -iname '*.iso' -o -iname '*.chd' -o -iname '*.img' \
            -o -iname '*.mcd' -o -iname 'SLUS_*' -o -iname 'STAGE.DIR' -o -iname 'recompiled_out*' -o -iname 'seal.txt' \))
    while IFS= read -r file; do problems+=("personal build: ${file#"$work"/}"); done < <(
        find "$work" -type f \( -name 'libmgsgame.so' -o -name 'PERSONAL_BUILD.txt' \))
    while IFS= read -r file; do
        # No early exit in the readers: with pipefail a closed pipe would hide a match.
        if [[ "$(strings -n 8 "$file" | grep -cE '^MGS-PERSONAL-BUILD|^(func|overlay)_[0-9a-zA-Z]*800[0-9A-F]{5}' || true)" != 0 ]]; then
            problems+=("translated game code in ${file#"$work"/}")
        fi
        # A PS-X executable under any name.
        if [[ "$(head -c 8 "$file" | tr -d '\0')" == 'PS-X EXE' ]]; then problems+=("game executable: ${file#"$work"/}"); fi
    done < <(find "$work" -type f)
    if [[ ${#problems[@]} -gt 0 ]]; then
        echo "FAIL $package"
        printf '  %s\n' "${problems[@]}"
        status=1
    else
        echo "ok   $package"
    fi
    rm -rf "$work"
    trap - EXIT
done
exit $status
