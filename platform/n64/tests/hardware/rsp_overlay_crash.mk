BUILD_DIR := .
N64 := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
SOURCE_DIR := $(N64)/src/render/display
include $(N64)/mk/sdk.mk
include $(N64_INST)/include/n64.mk

N64_C_AND_CXX_FLAGS += -L$(N64_LIBDIR)
N64_CFLAGS += -I$(ROOT) -I$(N64) -DKI_N64_CRASH_RSP_OVERLAYS=1 -Wno-unused-function
N64_LDFLAGS += --wrap=usb_write --wrap=memalign --wrap=__inspector_assertion \
    --wrap=rspq_overlay_register --wrap=rspq_overlay_register_static \
    --wrap=rspq_overlay_unregister --wrap=rspq_close
N64_ROM_TITLE := "KI RSP Crash Probe"

.DEFAULT_GOAL := all
.PHONY: all
all: check.z64
check.elf: probe.o pitched_copy.o rsp_pitched_copy.o
pitched_copy.o: $(N64)/src/render/display/pitched_copy.c
	$(N64_CC) $(N64_CFLAGS) -c $< -o $@
probe.o: $(N64)/tests/hardware/rsp_overlay_crash.c $(wildcard $(N64)/src/diagnostics/crash*.h)
	$(N64_CC) $(N64_CFLAGS) -c $< -o $@
