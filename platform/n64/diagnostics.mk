# Hardware component ROMs. Boot and audio diagnostics of the game are settings
# in mk/profiles/diagnostics.mk.
# gmake -f platform/n64/diagnostics.mk hw-video
KI_N64_MAKEFILE := $(abspath $(lastword $(MAKEFILE_LIST)))
include $(dir $(KI_N64_MAKEFILE))Makefile
ifeq ($(CURDIR),$(OUT))
.PHONY: hw-video
hw-video: ki-hw-video.z64
$(BUILD_DIR)/ki-hw-video.elf: $(BUILD_DIR)/hw-video.o
$(BUILD_DIR)/hw-video.o: $(ROOT)/platform/n64/tests/hardware/hw-video.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
endif
