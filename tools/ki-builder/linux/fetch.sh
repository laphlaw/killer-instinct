#!/bin/bash
# One xargs worker. Only verified files may enter the private runtime.
set -euo pipefail
dist=$1
stage=$2
offline=$3
hash=$4
url=$5
name=${url##*/}
file=$dist/$name
case "$url" in
    pool/*) url=https://archive.ubuntu.com/ubuntu/$url ;;
    https://*) ;;
    *) echo "Invalid download location for $name" >&2; exit 1 ;;
esac

verify() {
    local actual
    actual=$(sha256sum < "$1")
    if [[ ${actual%% *} != "$hash" ]]; then
        echo "ki-build: SHA-256 mismatch for $name. Refusing to use it." >&2
        exit 1
    fi
}

if [[ ! -f $file ]]; then
    if ((offline)); then
        echo "ki-build: Missing $name. Run ./ki-build --setup online first." >&2
        exit 255
    fi
    tmp=$(mktemp "$dist/.part.XXXXXXXX")
    trap 'rm -f -- "$tmp"' EXIT
    curl -q -fsSL --proto '=https' --retry 3 --connect-timeout 20 --max-time 300 \
        -o "$tmp" "$url" || { echo "Could not fetch $name" >&2; exit 1; }
    verify "$tmp"
    mv -fT -- "$tmp" "$file"
else
    verify "$file"
fi
# Expose only this lock's files, never unrelated wheels in the download cache.
ln -- "$file" "$stage/$name"
