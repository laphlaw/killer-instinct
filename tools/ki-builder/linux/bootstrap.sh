#!/bin/bash
# Minimal host bootstrap. All compilers and asset tools run inside the private root.
set -euo pipefail
SECONDS=0
umask 077
export PATH=/usr/bin:/bin
unset BASH_ENV ENV LD_LIBRARY_PATH LD_PRELOAD TAR_OPTIONS
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
repo=$(cd "$here/../../.." && pwd -P)
lock=$here/downloads.lock
cache=
output=$repo/build/native
offline=0
action=
menu=0
target=summercart
method=
args=()

fail() { echo "ki-build: $*" >&2; exit 1; }
set_action() {
    [[ -z $action ]] || fail "Choose one of --check, --setup or --assets DIR."
    action=$1
}

while (($#)); do
    case $1 in
        -h|--help)
            cat <<'HELP'
Usage: ./ki-build [--method native|docker] (--check | --setup | --assets DIR) [--cache DIR] [--offline]
                  [--output DIR] [--target summercart|everdrive] [--year original|2025]
                  [--voices auto|none|both|ultra-combo|combo-breaker] [--include-menu]

Linux x86-64: check the host bootstrap, prepare the private SDK, or build a ROM.
Tools default to ~/KI-Builder/build/ki-build-cache/. Output defaults to build/native/.
HELP
            exit 0 ;;
        --method|--method=native)
            [[ -z $method ]] || fail "Choose only one build method."
            method=native
            if [[ $1 == --method ]]; then
                [[ ${2:-} == native ]] || fail "Choose --method native or docker."
                shift
            fi ;;
        --include-menu) menu=1; args+=("$1") ;;
        --check|--setup) set_action "$1" ;;
        --offline) offline=1; args+=("$1") ;;
        --assets|--cache|--output|--target|--year|--voices|--assets=*|--cache=*|--output=*|--target=*|--year=*|--voices=*)
            flag=${1%%=*}
            if [[ $flag == "$1" ]]; then
                shift
                value=${1:-}
            else
                value=${1#*=}
            fi
            [[ -n $value && $value != --* ]] || fail "$flag requires a value."
            case $flag in
                --assets) set_action "$flag"; assets=$value ;;
                --cache) cache=$value ;;
                --target) target=$value; args+=("$flag" "$value") ;;
                --output) output=$value ;;
                *) args+=("$flag" "$value") ;;
            esac ;;
        --ares*|--toolchain*) fail "External executables are unavailable in the isolated Linux build." ;;
        *) fail "Unknown option $1. See ./ki-build --help." ;;
    esac
    shift
done

[[ -n $action ]] || fail "See ./ki-build --help."
if ((menu)) && [[ $action != --assets || $target != summercart ]]; then
    fail '--include-menu requires a SummerCart64 ROM build.'
fi
for tool in bwrap bsdtar curl sha256sum xargs realpath mktemp; do
    command -v "$tool" >/dev/null || fail "Missing $tool. See docs/native-builder.md."
done
if [[ $action == --assets ]]; then
    [[ -d $assets ]] || fail "--assets must be a directory."
    assets=$(realpath -- "$assets")
    output=$(realpath -m -- "$output")
fi
[[ -e $repo/.git || -f $repo/.ki-native.zip ]] || fail "Run from a Git checkout."
if [[ -z $cache ]]; then
    [[ -n ${HOME:-} ]] || fail "Set HOME or specify --cache DIR."
    cache=$HOME/KI-Builder/build/ki-build-cache
fi
cache=$(realpath -m -- "$cache")
sandbox=(bwrap --unshare-all --die-with-parent --clearenv)
"${sandbox[@]}" --ro-bind / / /bin/true || fail "Bubblewrap needs unprivileged namespaces."
if [[ $action == --check ]]; then
    echo "Tool cache: $cache"
    echo "Linux x86-64 bootstrap checks passed"
    exit
fi

cache=$cache/linux-x86_64
mkdir -p "$cache/downloads" "$repo/build"
temp=$(mktemp -d "$cache/.run.XXXXXXXX")
cleanup() {
    if [[ -n ${pending:-} ]]; then rm -f -- "$pending" "$pending.menu"; fi
    rm -rf -- "$temp"
}
pending=
trap cleanup EXIT
root=$temp/root
mkdir -p "$root"/{proc,dev,tmp,src,dist,cache,inputs,out,git,common} "$temp/files" "$temp/work" "$temp/out"
if ((offline)); then
    echo "Checking cached Linux tools and N64 GCC 16.2.0 offline"
else
    echo "Fetching missing Linux tools and verifying downloads (includes N64 GCC 16.2.0)"
fi
xargs -r -n2 -P8 /bin/bash -p "$here/fetch.sh" "$cache/downloads" "$temp/files" "$offline" < "$lock"

echo "Preparing isolated Linux build environment"
for deb in "$temp/files/"*.deb; do
    bsdtar -xOf "$deb" 'data.tar.*' | bsdtar -xf - --no-same-owner -C "$root"
done
for dir in bin sbin lib lib64; do ln -s "usr/$dir" "$root/$dir"; done
ln -sf gcc "$root/usr/bin/cc"
ln -sf g++ "$root/usr/bin/c++"
ln -sf gawk "$root/usr/bin/awk"
ln -sf dash "$root/usr/bin/sh"
cat > "$root/usr/bin/shasum" <<'SH'
#!/bin/sh
[ "$#" = 3 ] && [ "$1" = -a ] && [ "$2" = 256 ] || exit 2
exec sha256sum "$3"
SH
chmod +x "$root/usr/bin/shasum"
# Ubuntu's pip imports the system CA bundle even during an offline venv install.
mkdir -p "$root/etc/ssl/certs"
cat "$root"/usr/share/ca-certificates/mozilla/*.crt > "$root/etc/ssl/certs/ca-certificates.crt"

# Separate SDK/helper receipts across compiler, library and Python updates.
version=$(sha256sum < "$lock")
sdk=$cache/${version%% *}
mkdir -p "$sdk"
sandbox+=(--ro-bind "$root" / --proc /proc --dev /dev --tmpfs /tmp
    --setenv HOME /tmp --setenv PATH /usr/bin:/bin --setenv LC_ALL C.UTF-8
    --setenv KI_LINUX_SANDBOX 1
    --ro-bind "$repo" /src --bind "$temp/work" /src/build
    --ro-bind "$temp/files" /dist --bind "$sdk" /cache --chdir /src)
if ((menu)); then
    /bin/bash -p "$here/../menu/fetch.sh" "$cache/menu" "$offline"
    mkdir "$temp/files/menu"
    sandbox+=(--ro-bind "$cache/menu" /dist/menu)
fi
# A linked checkout's .git file points outside the read-only checkout mount.
if [[ -f $repo/.git ]]; then
    read -r label gitdir < "$repo/.git"
    [[ $label == gitdir: && -n $gitdir ]] || fail "Invalid .git file."
    [[ $gitdir == /* ]] || gitdir=$repo/$gitdir
    sandbox+=(--ro-bind "$gitdir" /git --setenv GIT_DIR /git --setenv GIT_WORK_TREE /src)
    if [[ -f $gitdir/commondir ]]; then
        common=$(<"$gitdir/commondir")
        [[ $common == /* ]] || common=$gitdir/$common
        echo /common > "$temp/commondir"
        sandbox+=(--ro-bind "$common" /common --ro-bind "$temp/commondir" /git/commondir)
    fi
fi
if [[ $action == --assets ]]; then
    sandbox+=(--ro-bind "$assets" /inputs --bind "$temp/out" /out)
    args+=(--assets /inputs --output /out)
else
    args+=(--setup)
fi
"${sandbox[@]}" /usr/bin/python3 -Bs tools/ki-builder/native_build.py --cache /cache "${args[@]}"
if [[ $action == --assets ]]; then
    mkdir -p -- "$output"
    # Keep the final rename atomic even if the output and cache are on different disks.
    roms=("$temp/out/"*.z64)
    [[ ${#roms[@]} == 1 && -f ${roms[0]} ]] || fail "Expected one completed ROM."
    pending=$(mktemp "$output/.ki-build.XXXXXXXX")
    cp -- "${roms[0]}" "$pending"
    if ((menu)); then
        # Do not mount the user's output directory inside the sandbox.
        previous=
        dest="$output/sc64menu.n64"
        [[ -s $temp/out/sc64menu.n64 ]] || fail "Expected a completed SummerCart64 menu."
        cp -- "$temp/out/sc64menu.n64" "$pending.menu"
        if [[ -f $dest || -L $dest ]]; then
            previous=$pending.previous
            mv -T -- "$dest" "$previous"
        fi
        if ! mv -fT -- "$pending.menu" "$dest" || ! mv -fT -- "$pending" "$output/${roms[0]##*/}"; then
            if [[ -n $previous ]]; then
                mv -fT -- "$previous" "$dest"
            elif [[ ! -e $pending.menu ]]; then
                rm -f -- "$dest"
            fi
            fail "Could not install the menu and ROM."
        fi
        if [[ -n $previous ]]; then rm -f -- "$previous"; fi
        echo "Menu: $dest"
    else
        mv -fT -- "$pending" "$output/${roms[0]##*/}"
    fi
    pending=
    echo "Ready: $output/${roms[0]##*/}"
    checksum=$(sha256sum < "$output/${roms[0]##*/}")
    echo "SHA-256: ${checksum%% *}"
    elapsed=$SECONDS
    printf 'Build time: %02d:%02d:%02d (hh:mm:ss)\n' \
        "$((elapsed / 3600))" "$((elapsed / 60 % 60))" "$((elapsed % 60))"
fi
