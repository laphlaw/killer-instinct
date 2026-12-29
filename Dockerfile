# Docker selects the native Linux AMD64 or ARM64 tools from this pinned index.
# See tools/docker/Toolchain.Dockerfile for the source build.
FROM ghcr.io/laphlaw/ki-builder-tools:3b19689-gzip@sha256:f4c47defec2c44c140673df712ece7eae937e222da31f099ee7cacc563b5130a
COPY . .
ENTRYPOINT ["bash", "tools/docker/build-n64.sh"]
