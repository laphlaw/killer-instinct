# The decoder runs on the build host, including for cross builds. Only the
# desktop asset pipeline can make missing banks. Other consumers can reuse
# a prebuilt header without opening an arcade ROM or disk.
PORTRAIT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
PORTRAIT_BANKS := $(addprefix $(PORTRAIT_ROOT)/assets/generated/selection/,selection-movies.bin selection-ui.bin)
PORTRAIT_HEADER := $(PORTRAIT_ROOT)/build/generated/portrait_timing.h
PORTRAIT_HOST_CC ?= cc

ifneq ($(or $(PORTRAIT_BUILD_BANKS),$(filter 2,$(words $(wildcard $(PORTRAIT_BANKS))))),)
PORTRAIT_TIMING := $(PORTRAIT_HEADER)
PORTRAIT_SOURCES := $(PORTRAIT_ROOT)/tools/assets/build_portrait_timing.c $(PORTRAIT_ROOT)/runtime/movie.c
PORTRAIT_CFLAGS := -std=c11 -O2 -ffp-contract=off -I"$(PORTRAIT_ROOT)" -I"$(PORTRAIT_ROOT)/core" \
    -DKI_FRAME_EXPORT -DKI_CASTLE_CLOCK
$(PORTRAIT_HEADER): $(PORTRAIT_SOURCES) $(PORTRAIT_BANKS) $(lastword $(MAKEFILE_LIST))
	@mkdir -p "$(@D)"
	@set -eu; work=$$(mktemp -d "$@.XXXXXXXX"); trap 'rm -rf "$$work"' EXIT; \
	    $(PORTRAIT_HOST_CC) $(PORTRAIT_CFLAGS) -MM -MP -MT "$@" $(PORTRAIT_SOURCES) > "$$work/deps"; \
	    $(PORTRAIT_HOST_CC) $(PORTRAIT_CFLAGS) $(PORTRAIT_SOURCES) -lm -o "$$work/host"; \
	    "$$work/host" $(foreach bank,$(PORTRAIT_BANKS),"$(bank)") > "$$work/header"; \
	    mv "$$work/deps" "$@.d"; \
	    mv "$$work/header" "$@"
-include $(PORTRAIT_HEADER).d
else
PORTRAIT_TIMING := $(wildcard $(PORTRAIT_HEADER))
endif

.PHONY: portrait-timing
portrait-timing: $(PORTRAIT_TIMING)
ifeq ($(PORTRAIT_TIMING),)
	@echo "Selection banks unavailable, keeping the session timing fallback."
endif
