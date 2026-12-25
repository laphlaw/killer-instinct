# The installed SDK, cross-compiler, and matching sources share a local root.
N64_SDK_ROOT ?= $(HOME)/.local/share/libdragon
N64_INST ?= $(N64_SDK_ROOT)/sdk
N64_GCCPREFIX ?= $(N64_SDK_ROOT)/toolchain
LIBDRAGON_SRC ?= $(N64_SDK_ROOT)/src/libdragon
T3D_SRC ?= $(N64_SDK_ROOT)/src/tiny3d
export N64_INST N64_GCCPREFIX
