#!/bin/bash
# Native macOS starts from Apple tools alone, even when opened from Finder.
set -euo pipefail
umask 077
SECONDS=0
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
unset PYTHONPATH PYTHONHOME PYTHONUSERBASE VIRTUAL_ENV BASH_ENV ENV TAR_OPTIONS
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
fail() { echo "ki-build: $*" >&2; exit 1; }
case $(uname -m) in
    arm64)
        machine=arm64
        arch=aarch64
        hash=31560ea435133f1f81691492e56a84471e618ce242a835eb87e24c79c57c993c ;;
    x86_64)
        machine=x86_64
        arch=x86_64
        hash=9e108fdb39f20ebcd1e618c3ece8d34e9b98731429e5f81729c867e94604b191 ;;
    *) fail 'Unsupported Mac architecture.' ;;
esac
cache=$HOME/KI-Builder/build/ki-build-cache
offline=0
check=0
action=
args=("$@")
while (($#)); do
    option=${1%%=*}
    case $option in
        --cache|--assets|--target|--year|--voices|--toolchain|--output|--ares|--method)
            if [[ $1 == *=* ]]; then
                value=${1#*=}
            else
                shift
                value=${1:-}
            fi
            [[ -n $value && $value != --* ]] || fail "$option requires a value."
            case $option in
                --cache) cache=$value ;;
                --assets) [[ -d $value ]] || fail '--assets must be a directory.' ;;
                --method) [[ $value == native ]] || fail 'Choose --method native or docker.' ;;
            esac ;;
        *) [[ $1 == "$option" ]] || fail "Unexpected value for $option." ;;
    esac
    case $option in
        --assets|--setup|--check)
            [[ -z $action ]] || fail 'Choose only one of --assets, --setup or --check.'
            action=$option
            if [[ $option == --check ]]; then check=1; fi ;;
        --cache|--target|--year|--voices|--toolchain|--output|--ares|--method) ;;
        --offline) offline=1 ;;
        -h|--help)
            cat <<'HELP'
Usage: ./ki-build [--method native|docker] (--check | --setup | --assets DIR) [--cache DIR] [--offline]
                  [--target summercart|everdrive] [--year original|2025] [--output DIR]
                  [--voices auto|none|both|ultra-combo|combo-breaker] [--include-menu]
                  [--toolchain DIR] [--ares FILE]

Native builds cache private tools in ~/KI-Builder/build/ki-build-cache/.
The patched SummerCart64 menu requires Docker. Default output is build/native/.
HELP
            exit 0 ;;
        --include-menu) fail '--include-menu requires --method docker.' ;;
        *) fail "Unknown option $1. See ./ki-build --help." ;;
    esac
    shift
done
[[ -n $action ]] || fail 'See ./ki-build --help.'
[[ -n $cache && $cache != *[[:space:]]* ]] || fail 'Choose a cache path without spaces.'
base=$cache/darwin-$machine
archive=$base/downloads/$hash.tar.gz
if ((check)) && [[ ! -f $archive ]]; then
    xcode-select -p >/dev/null || fail 'Install Apple Command Line Tools first.'
    echo "Tool cache: $cache"
    echo 'Mac bootstrap checks passed. Run --setup to prepare private Python and FFmpeg.'
    exit
fi
if [[ ! -f $archive ]] && ((offline)); then
    fail 'Missing cached Mac Python. Run ./ki-build --setup online first.'
fi
temp=$(mktemp -d /private/tmp/ki-python.XXXXXXXX)
trap 'rm -rf -- "$temp"' EXIT
verify() {
    local actual
    actual=$(shasum -a 256 < "$1")
    [[ ${actual%% *} == "$hash" ]] || fail 'Mac Python SHA-256 mismatch. Choose another --cache directory.'
}
if [[ ! -f $archive ]]; then
    echo 'Downloading private Python 3.14.11 for Mac'
    url=https://github.com/astral-sh/python-build-standalone/releases/download/20261215
    curl -q -fsSL --proto '=https' --retry 2 --connect-timeout 20 --max-time 300 \
        -o "$temp/python.tar.gz" "$url/cpython-3.14.11%2B20261215-$arch-apple-darwin-install_only_stripped.tar.gz"
    verify "$temp/python.tar.gz"
    mkdir -p "$base/downloads"
    mv "$temp/python.tar.gz" "$archive"
else
    verify "$archive"
fi
tar -xf "$archive" -C "$temp"
"$temp/python/bin/python3" -I -B -u "$here/../mac_tools.py" "$SECONDS" "${args[@]}"
