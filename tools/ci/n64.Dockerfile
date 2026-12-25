# syntax=docker/dockerfile:1
# N64 toolchain and SDK at the versions in platform/n64/README.md, laid out
# like the local install: $N64_SDK_ROOT/{toolchain,sdk,src/libdragon,src/tiny3d}.
# CI builds this once and keeps the layers in the GitHub Actions cache.

ARG BASE_IMAGE=ubuntu:24.04

# GCC 14.2.0, binutils 2.44 and newlib 4.4.0.20231231, built with the libdragon
# script from just before it moved to GCC 14.4.
FROM ${BASE_IMAGE} AS toolchain
ENV N64_INST=/opt/libdragon/toolchain
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        bzip2 ca-certificates file g++ gcc libmpc-dev libmpfr-dev make patch texinfo wget \
        zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*
# Fetch the sources the script would download, from a mirror that answers, and
# check them. The script skips a download when the file is already there.
COPY n64-toolchain.sha256 /tmp/
RUN set -eu; mkdir -p /tmp/toolchain; cd /tmp/toolchain; \
    while read -r sha urls; do \
        for url in $urls; do \
            file=${url##*/}; \
            wget -q --tries=3 --timeout=60 -O "$file" "$url" && break || rm -f "$file"; \
        done; \
        echo "$sha  $file" | sha256sum -c -; \
    done < /tmp/n64-toolchain.sha256
RUN BUILD_PATH=/tmp/toolchain bash /tmp/toolchain/build-toolchain.sh > /tmp/toolchain.log 2>&1 \
    || { tail -n 80 /tmp/toolchain.log; exit 1; } \
    && rm -rf /tmp/toolchain "$N64_INST/share/locale" "$N64_INST/share/man" "$N64_INST/share/info"

FROM ${BASE_IMAGE}
ENV N64_SDK_ROOT=/opt/libdragon
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ca-certificates g++ gcc git make patch perl python3 \
    && rm -rf /var/lib/apt/lists/* \
    && ln -s /usr/bin/make /usr/local/bin/gmake
COPY --from=toolchain /opt/libdragon/toolchain /opt/libdragon/toolchain
COPY n64-sdk.txt /tmp/
RUN set -eu; \
    while read -r url commit; do \
        name=${url##*/}; \
        git init -q "$N64_SDK_ROOT/src/$name"; \
        git -C "$N64_SDK_ROOT/src/$name" fetch -q --depth 1 "https://github.com/$url" "$commit"; \
        git -C "$N64_SDK_ROOT/src/$name" checkout -q FETCH_HEAD; \
    done < /tmp/n64-sdk.txt; \
    cd "$N64_SDK_ROOT/src/libdragon"; \
    export N64_INST="$N64_SDK_ROOT/sdk" N64_GCCPREFIX="$N64_SDK_ROOT/toolchain"; \
    make -j"$(nproc)" install-mk; \
    make -j"$(nproc)" libdragon tools; \
    make -j"$(nproc)" install tools-install; \
    make clobber
