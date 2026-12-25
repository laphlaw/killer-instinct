# Standalone test ROM for the real-time Rareware badge (attract scene 77).
#   gmake -C <out> -f <checkout>/platform/n64/tests/frontend/rare-logo.mk \
#       [RARE_DATA=<dir with rare_logo3d_data.h>] [RARE_LOGO_CAPTURE=1]
# It builds rare-logo-test.z64 (real time, looping) or
# rare-logo-capture.z64 (each picture held for a screenshot).
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../../..)
N64 := $(ROOT)/platform/n64
include $(N64)/mk/sdk.mk
include $(N64)/mk/warnings.mk
T3D_DIR := $(CURDIR)/tiny3d
T3D_PATCH := $(N64)/third_party/tiny3d/chicago_rooftop.patch
include $(N64_INST)/include/n64.mk

RARE_DATA ?= $(N64)/assets/opening/rare
RARE_LOGO_CAPTURE ?= 0
BUILD_DIR := .
MEDIA := $(N64)/src/frontend/media
ROM := rare-logo-$(if $(filter 1,$(RARE_LOGO_CAPTURE)),capture,test)
.DEFAULT_GOAL := $(ROM).z64
N64_ROM_TITLE := "KI Rare Logo Test"
# Link the SDK's libdragon, not an older copy beside the compiler.
N64_C_AND_CXX_FLAGS += -L$(N64_LIBDIR)
N64_CFLAGS += -std=gnu2x -I$(T3D_DIR)/src -I$(MEDIA) -I$(RARE_DATA) \
    -DRARE_LOGO_CAPTURE=$(RARE_LOGO_CAPTURE)

DRIVER := rare-logo-test-c$(RARE_LOGO_CAPTURE).o
$(ROM).elf: $(DRIVER) rare_logo3d.o $(T3D_DIR)/build/libt3d.a
$(DRIVER): $(N64)/tests/frontend/rare-logo-test.c $(MEDIA)/rare_logo3d.h $(T3D_DIR)/build/libt3d.a
	$(N64_CC) $(N64_CFLAGS) $(KI_N64_C_WARNINGS) -MMD -MP -c $< -o $@
rare_logo3d.o: $(MEDIA)/rare_logo3d.c $(MEDIA)/rare_logo3d.h $(RARE_DATA)/rare_logo3d_data.h \
    $(T3D_DIR)/build/libt3d.a
	$(N64_CC) $(N64_CFLAGS) $(KI_N64_C_WARNINGS) -MMD -MP -c $< -o $@

# The Tiny3D copy the game's opening modules link, patched the same way.
$(T3D_DIR)/build/libt3d.a: $(N64)/mk/sdk.mk $(T3D_PATCH) $(T3D_SRC)/Makefile
	rm -rf "$(T3D_DIR)" && mkdir -p "$(T3D_DIR)"
	cp -R $(T3D_SRC)/Makefile $(T3D_SRC)/src "$(T3D_DIR)/"
	cd "$(T3D_DIR)" && patch -s -f -p1 -F 0 < "$(T3D_PATCH)"
	$(MAKE) -C "$(T3D_DIR)" build/libt3d.a
-include *.d
