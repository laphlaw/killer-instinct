# The only build context input is the filesystem from the verified v0.4.0 menu.
FROM ghcr.io/laphlaw/ki-builder-tools:3b19689-gzip@sha256:f4c47defec2c44c140673df712ece7eae937e222da31f099ee7cacc563b5130a AS menu
WORKDIR /menu
# N64FlashcartMenu v0.4.0 + PR #526. Fetch code only and use the pinned submodules.
RUN git init -q && git remote add origin https://github.com/n64brew/N64FlashcartMenu.git && \
    git config remote.origin.promisor true && git config remote.origin.partialclonefilter blob:none && \
    git fetch --depth=1 --filter=blob:none origin 1933f3efe74a3169b1cf3f5859ea22a97b84046c && \
    git sparse-checkout set src metadata && git checkout --detach FETCH_HEAD && \
    git submodule update --init --depth=1 --jobs=4
ENV N64_INST=/opt/menu-sdk N64_GCCPREFIX=/opt/libdragon/toolchain
RUN make -C libdragon -j4 install && \
    make -C libdragon/tools -j4 install TOOLS="n64tool n64metadata n64sym n64elfcompress ed64romconfig"
COPY N64FlashcartMenu.dfs build/N64FlashcartMenu.dfs
RUN --network=none make -j4 sc64 FILESYSTEM= MENU_VERSION=0.4.0 BUILD_TIMESTAMP='"HSync fix"' \
    N64_CXX="$N64_GCCPREFIX/bin/mips64-elf-g++ -L$N64_INST/mips64-elf/lib"

FROM scratch
COPY --from=menu /menu/output/sc64menu.n64 /
