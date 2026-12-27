# Docker selects the native Linux AMD64 or ARM64 tools from this pinned index.
# See tools/docker/Toolchain.Dockerfile for the source build.
FROM ghcr.io/laphlaw/ki-builder-tools:3b19689@sha256:fe008be5490d9007f2218789502155d20917fcd2584145115e9184e264ea1286
COPY . .
ENTRYPOINT ["bash", "tools/docker/build-n64.sh"]
