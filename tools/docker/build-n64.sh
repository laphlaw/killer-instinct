#!/usr/bin/env bash
# The game files live only in this disposable container and on the user's machine.
set -euo pipefail

case "${1:-}" in
    summercart) rom=Killer-Instinct.z64; options=() ;;
    everdrive) rom=Killer-Instinct-ED-v2.5.z64; options=(N64_EVERDRIVE_V25=1) ;;
    *) echo "Choose summercart or everdrive." >&2; exit 2 ;;
esac

if [[ ! -d /roms || -z "$(ls -A /roms)" ]]; then
    echo "Put your kinst.zip and kinst.chd (or kinst.raw) in the roms folder and run again." >&2
    exit 1
fi

source build/asset-python/bin/activate
if [[ "${KI_BUILDER_VOICES:-}" == 1 ]]; then
    python3 tools/docker/announcer.py
fi
python3 tools/assets/setup.py --rom-dir /roms --target n64 --jobs 4
if [[ "${KI_BUILDER_YEAR:-}" == custom ]]; then
    echo "Preparing the custom Ultra 64 narration..."
    python3 tools/assets/make_ultra64_2025.py --year-clip assets/generated/audio/year.wav \
        --output build/arcade/custom-narration.wav
    options+=("N64_CUSTOM_NARRATION=$PWD/build/arcade/custom-narration.wav")
fi
make -j4 n64 "${options[@]}"

# Publish only a complete ROM, leaving any previous output intact on failure.
temp=$(mktemp "/output/.$rom.XXXXXX")
trap 'rm -f "$temp"' EXIT
cp "build/n64-game/$rom" "$temp"
chmod 644 "$temp"
mv -f "$temp" "/output/$rom"
echo "Ready: output/$rom"
