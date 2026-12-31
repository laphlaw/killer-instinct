#!/bin/bash
# Fetch outside the Linux network sandbox. native_menu.py verifies every input
# again before Make sees any build rules, including on offline builds.
set -euo pipefail
cache=$1
offline=$2
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
rev=1933f3efe74a3169b1cf3f5859ea22a97b84046c
mkdir -p "$cache"
temp=$(mktemp -d "$cache/.menu.XXXXXXXX")
trap 'rm -rf -- "$temp"' EXIT
missing() {
    if ((offline)); then
        echo "ki-build: Missing cached SummerCart64 menu inputs. Run once with --include-menu online." >&2
        exit 1
    fi
}
if [[ ! -f $cache/$rev.tar ]]; then
    missing
    echo "Downloading SummerCart64 menu code at $rev"
    command -v git >/dev/null || { echo 'Install Git for the optional menu build.' >&2; exit 1; }
    (
        unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE
        export GIT_TERMINAL_PROMPT=0 GIT_CONFIG_NOSYSTEM=1 GIT_CONFIG_GLOBAL=/dev/null
        cd "$temp"
        git init -q
        git remote add origin https://github.com/n64brew/N64FlashcartMenu.git
        git config remote.origin.promisor true
        git config remote.origin.partialclonefilter blob:none
        git fetch -q --depth=1 --filter=blob:none origin "$rev"
        git sparse-checkout set src metadata
        git checkout -q --detach "$rev"
        COPYFILE_DISABLE=1 tar -cf code.tar Makefile metadata src
    )
    mv -f "$temp/code.tar" "$cache/$rev.tar"
fi
while read -r hash url; do
    if [[ ! -f $cache/$hash ]]; then
        missing
        echo "Downloading ${url##*/}"
        curl -q -fsSL --proto '=https' --retry 2 --connect-timeout 15 --max-time 300 \
            -o "$temp/file" "$url"
        mv -f "$temp/file" "$cache/$hash"
    fi
done < "$here/downloads.lock"
