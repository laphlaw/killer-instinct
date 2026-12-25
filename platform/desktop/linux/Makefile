# Native SDL adapter over the shared desktop game. Private extracted headers
# and packaged assets are reused; no retail extraction or sudo during builds.
.DEFAULT_GOAL := all
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
OUT ?= $(ROOT)/build/linux
DESKTOP_RESOURCES ?= $(ROOT)/build/desktop/Resources
include $(ROOT)/version.mk
BIN := $(OUT)/killer-instinct
RELEASE_BIN := $(OUT)/Killer-Instinct-Linux-v$(KI_VERSION)
DESKTOP_PLATFORM := linux
include $(ROOT)/platform/desktop/game/sources.mk
include $(ROOT)/core/sources.mk
CC := gcc
CXX := g++
CPPFLAGS := $(shell pkg-config --cflags sdl2)
OBJ := $(OUT)
SDL_PLATFORM_OBJECTS := platform_files posix_system
include $(ROOT)/platform/desktop/shared/sdl/sources.mk
all: $(BIN)
	@printf '%s\n' "$(BIN)"
ifeq ($(DESKTOP_RELEASE),1)
all: release-bin
endif

release-bin: $(RELEASE_BIN)
	@printf '%s\n' "$(RELEASE_BIN)"

run: all
	KI_RESOURCES="$${KI_RESOURCES:-$(DESKTOP_RESOURCES)}" "$(BIN)"

$(RELEASE_BIN): $(BIN)
	cp -p "$<" "$@"
# Old dependency files name sources from earlier layouts. Ignore them once
# and rebuild every object before loading the new dependency graph.
LAYOUT_STAMP := $(OUT)/.desktop-directory-layout-v3
$(LAYOUT_STAMP): | $(OUT)
	rm -f "$(OUT)"/*.d
	touch "$@"
$(OBJECTS): $(ROOT)/platform/desktop/linux/Makefile $(LAYOUT_STAMP)
$(OUT)/main.o $(OUT)/timing.o: $(OUT)/%.o: $(ROOT)/platform/desktop/linux/%.c | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OUT)/platform_files.o: $(ROOT)/platform/desktop/linux/files.c | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OUT)/posix_system.o: $(ROOT)/platform/desktop/shared/posix_system.c | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OUT)/diagnostics.o: $(ROOT)/platform/desktop/linux/diagnostics.cpp | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c "$<" -o "$@"
$(BIN): $(OBJECTS)
	$(CXX) $^ $(shell pkg-config --libs sdl2) -lm -ldl -o "$@"
ifneq ($(wildcard $(LAYOUT_STAMP)),)
-include $(wildcard $(OUT)/*.d)
endif
.PHONY: all release-bin run
