# Keep the compiler layer independent of game and asset changes.
FROM ubuntu:24.04 AS sdk
ENV N64_SDK_ROOT=/opt/libdragon GIT_LFS_SKIP_SMUDGE=1
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential bzip2 ca-certificates curl file git libmpc-dev libmpfr-dev patch perl \
    python3 texinfo zlib1g-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /setup
COPY tools/ci/n64-toolchain.sha256 tools/ci/n64-sdk.txt tools/ci/
COPY tools/setup_n64.py tools/
RUN python3 -u tools/setup_n64.py -j4

FROM ubuntu:26.04 AS tools-amd64
ENV N64_SDK_ROOT=/opt/libdragon PYTHONUNBUFFERED=1
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential ca-certificates git patch python3 python3-venv ffmpeg mame-tools \
    liblz4-1 libzstd1 libmpc3 libmpfr6 zlib1g-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /ki
COPY tools/assets/requirements.txt /tmp/requirements.txt
RUN python3 -m venv build/asset-python && \
    build/asset-python/bin/pip install --no-cache-dir -r /tmp/requirements.txt && \
    sha256sum /tmp/requirements.txt | cut -d' ' -f1 > build/asset-python/requirements.sha256
COPY --from=sdk /opt/libdragon /opt/libdragon
# ARM64 uses the same tools, pinned before any project source is copied.
FROM ghcr.io/laphlaw/ki-builder-tools:dc5930b-arm64@sha256:9dbbd96392a9c2e55afce26188de384f2f2e78ee8961126755f40e39906848f2 AS tools-arm64

# BuildKit skips the unused toolchain stages for the selected Linux architecture.
FROM tools-${TARGETARCH} AS game
COPY . .
ENTRYPOINT ["bash", "tools/docker/build-n64.sh"]
