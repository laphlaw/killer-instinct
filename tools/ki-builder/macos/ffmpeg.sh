#!/bin/bash
# Build only the codecs and filters used by the N64 asset pipeline.
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/sbin:/sbin LC_ALL=C
make=$1
pkg_config=$2
prefix=$PWD/local
export PKG_CONFIG_LIBDIR=$prefix/lib/pkgconfig
fetch() {
    local file=$1 hash=$2 url=$3
    curl -q -fsSL --proto '=https' --retry 2 --connect-timeout 20 --max-time 300 -o "$file" "$url"
    echo "$hash  $file" | shasum -a 256 -c -
}
fetch ffmpeg.tar.xz 05ee0b03119b45c0bdb4df654b96802e909e0a752f72e4fe3794f487229e5a41 \
    https://ffmpeg.org/releases/ffmpeg-8.0.1.tar.xz
fetch x264.tar.gz cd71a7515b0e9a012e1ac9b1f8415bebcaf6fc97d4db32286642ac4c0fbe24f9 \
    https://codeload.github.com/mirror/x264/tar.gz/b35605ace3ddf7c1a5d67a2eb553f034aef41d55
mkdir x264 ffmpeg
tar -xf x264.tar.gz -C x264 --strip-components 1
tar -xf ffmpeg.tar.xz -C ffmpeg --strip-components 1
(
    cd x264
    ./configure --prefix="$prefix" --enable-static --disable-cli --disable-opencl --disable-asm
    "$make" -j8 install
)
cd ffmpeg
./configure --disable-autodetect --disable-doc --disable-debug --disable-network \
    --disable-programs --enable-ffmpeg --disable-everything --disable-x86asm \
    --enable-gpl --enable-static --disable-shared --enable-libx264 \
    --pkg-config="$pkg_config" --pkg-config-flags=--static \
    --enable-protocol=file,pipe \
    --enable-demuxer=rawvideo,wav,aiff,mp3,flac,ogg \
    --enable-muxer=h264,mpeg1video,rawvideo,data,pcm_s16le,pcm_f32le,wav \
    --enable-decoder=rawvideo,mp3,mp3float,vorbis,flac,opus,adpcm_ima_wav,pcm_* \
    --enable-encoder=libx264,mpeg1video,rawvideo,adpcm_ima_wav,pcm_s16le,pcm_f32le \
    --enable-parser=mpegaudio,flac,vorbis,opus --enable-bsf=filter_units,h264_metadata \
    --enable-filter=scale,format,pad,tpad,minterpolate,lutyuv,hqdn3d,volume,aresample,aformat
"$make" -j8 ffmpeg
# h264_metadata enables the H.264 parser used by filter_units. A filter listing
# alone can pass while the movie encoder rejects every H.264 frame.
dd if=/dev/zero bs=768 count=1 | ./ffmpeg -nostdin -v error -f rawvideo \
    -pixel_format rgb24 -video_size 16x16 -i pipe:0 -pix_fmt yuv420p \
    -c:v libx264 -bsf:v filter_units=remove_types=6 -f h264 probe.h264
test -s probe.h264
# A private executable must not pick up codecs from Homebrew or other local installs.
otool -L ffmpeg > linked.txt
if tail -n +2 linked.txt | grep -Ev '^[[:space:]]+(/usr/lib/|/System/Library/)'; then
    echo 'Unexpected external dependency in FFmpeg.' >&2
    exit 1
fi
