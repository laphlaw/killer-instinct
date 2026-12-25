.DEFAULT_GOAL := all
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
OUT ?= $(ROOT)/build/windows
include $(ROOT)/version.mk

CROSS ?= x86_64-w64-mingw32-
CC := $(CROSS)gcc
CXX := $(CROSS)g++
SDL2_SDK ?= $(OUT)/deps/SDL2-2.32.10
SDL2_ARCH := $(SDL2_SDK)/x86_64-w64-mingw32
DESKTOP_RESOURCES ?= $(ROOT)/build/desktop/Resources
WINDOWS_RESOURCES ?= $(DESKTOP_RESOURCES)
RELEASE := $(OUT)/Killer-Instinct-Windows-v$(KI_VERSION)
PACKAGE := $(OUT)/Killer-Instinct
BIN := $(PACKAGE)/Killer Instinct.exe
OBJ := $(OUT)/obj
SDL_PLATFORM_OBJECTS := platform_files

DESKTOP_PLATFORM := windows
include $(ROOT)/platform/desktop/game/sources.mk
include $(ROOT)/core/sources.mk
CPPFLAGS += -DSDL_MAIN_HANDLED -I"$(SDL2_ARCH)/include/SDL2"
include $(ROOT)/platform/desktop/shared/sdl/sources.mk

.PHONY: all release-package resources
all: $(PACKAGE)/Killer\ Instinct.exe resources
	@printf '%s\n' "$(BIN)"
ifeq ($(DESKTOP_RELEASE),1)
all: release-package
endif

release-package: $(PACKAGE)/Killer\ Instinct.exe resources
	rsync -a --delete-after --delay-updates "$(PACKAGE)/" "$(RELEASE)/"
	@printf '%s\n' "$(RELEASE)/Killer Instinct.exe"

resources: | $(PACKAGE)
	@test -d "$(WINDOWS_RESOURCES)/assets" && test -d "$(WINDOWS_RESOURCES)/presentation" && test -f "$(WINDOWS_RESOURCES)/DCS-LICENSE.txt" && test -f "$(WINDOWS_RESOURCES)/assets/fonts/BarlowSemiCondensed-SemiBold.ttf" && test -f "$(WINDOWS_RESOURCES)/FONT-LICENSE.txt" || { echo 'Set DESKTOP_RESOURCES or WINDOWS_RESOURCES to a prepared Resources directory'; exit 1; }
	rsync -r --delete --exclude=.DS_Store "$(WINDOWS_RESOURCES)/assets/" "$(PACKAGE)/assets/"
	rsync -r --delete --exclude=.DS_Store "$(WINDOWS_RESOURCES)/presentation/" "$(PACKAGE)/presentation/"
	cp "$(SDL2_ARCH)/bin/SDL2.dll" "$(PACKAGE)/SDL2.dll"
	cp "$(SDL2_SDK)/LICENSE.txt" "$(PACKAGE)/SDL2-LICENSE.txt"
	cp "$(WINDOWS_RESOURCES)/DCS-LICENSE.txt" "$(PACKAGE)/DCS-LICENSE.txt"
	cp "$(WINDOWS_RESOURCES)/FONT-LICENSE.txt" "$(PACKAGE)/FONT-LICENSE.txt"

$(PACKAGE):
	mkdir -p "$@"

# Ignore old dependency files until every object has been rebuilt for this layout.
LAYOUT_STAMP := $(OBJ)/.desktop-directory-layout-v3
$(LAYOUT_STAMP): | $(OBJ)
	rm -f "$(OBJ)"/*.d
	touch "$@"
$(OBJECTS): $(ROOT)/platform/desktop/windows/Makefile $(LAYOUT_STAMP)
$(OBJ)/platform_files.o: $(ROOT)/platform/desktop/windows/files.c | $(OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OBJ)/main.o $(OBJ)/timing.o $(OBJ)/diagnostics.o: $(OBJ)/%.o: $(ROOT)/platform/desktop/windows/%.c | $(OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(PACKAGE)/Killer\ Instinct.exe: $(OBJECTS) | $(PACKAGE)
	$(CXX) -mwindows -static $^ "$(SDL2_ARCH)/lib/libSDL2.dll.a" -lpsapi -lbcrypt -o "$@"

ifneq ($(wildcard $(LAYOUT_STAMP)),)
-include $(OBJECTS:.o=.d)
endif
