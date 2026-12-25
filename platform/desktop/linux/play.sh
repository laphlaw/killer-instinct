#!/bin/sh
set -eu
ki_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ki_data=${XDG_DATA_HOME:-"$HOME/.local/share"}/ki-port
mkdir -p "$ki_data"
cd "$ki_dir"
if [ "$#" -eq 0 ]; then set -- --original-ai-arcade; fi
ki_executable="$ki_dir/killer-instinct"
if [ ! -x "$ki_executable" ] && [ -x "$ki_dir/ki-prototype" ]; then
    ki_executable="$ki_dir/ki-prototype"
fi
exec "$ki_executable" "$@"
