# Arcade data rebuilt from the user's ROM files, kept under build/arcade.
# Reads ARCADE_ROM_DIR and the disk image; the tools report a missing or
# wrong input.
ifndef ARCADE_BUILD
ARCADE_SOURCE := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
ARCADE_BUILD := $(ARCADE_SOURCE)/build/arcade
ARCADE_PROGRAM := $(ARCADE_BUILD)/program.bin
# tools/assets/setup.py checks the user's ROM files and copies them to
# build/arcade/kinst, extracts the disk to build/arcade/kinst.raw, and installs
# the Python packages in build/asset-python. Use those unless told otherwise.
ifeq ($(ARCADE_ROM_DIR),)
ifneq ($(wildcard $(ARCADE_BUILD)/kinst/ki-l15d.u98),)
export ARCADE_ROM_DIR := $(ARCADE_BUILD)/kinst
endif
endif
ifneq ($(wildcard $(ARCADE_SOURCE)/build/asset-python/bin/python3),)
export PATH := $(ARCADE_SOURCE)/build/asset-python/bin:$(PATH)
endif
# The disk image setup.py extracts from kinst.chd. A kinst.raw in
# ARCADE_REFERENCE_DIR is used when setup has not run.
ARCADE_DISK ?= $(or $(wildcard $(ARCADE_BUILD)/kinst.raw),$(if $(ARCADE_REFERENCE_DIR),$(ARCADE_REFERENCE_DIR)/kinst.raw),$(ARCADE_BUILD)/kinst.raw)

# The boot stub takes about 15 seconds; the image is rebuilt only when the
# tools or the ROM change. Make cannot name a file whose path has a space, so
# if ARCADE_ROM_DIR has one, a changed ROM is not noticed: run
# `gmake -B arcade-program` after replacing it. The tool leaves an unchanged
# image alone, and the stamp records the run, so a tool change that gives the
# same image rebuilds nothing that reads it.
ARCADE_PROGRAM_STAMP := $(ARCADE_BUILD)/program.stamp
$(ARCADE_PROGRAM_STAMP): $(addprefix $(ARCADE_SOURCE)/tools/assets/,build_program_image.py boot_stub.py) \
    $(ARCADE_SOURCE)/tools/arcade_inputs.py \
    $(if $(findstring $(subst ,, ),$(ARCADE_ROM_DIR)),,$(wildcard $(ARCADE_ROM_DIR)/ki-l15d.u98))
	python3 "$<" --output "$(ARCADE_PROGRAM)"
	touch "$@"

$(ARCADE_PROGRAM): $(ARCADE_PROGRAM_STAMP)
	@test -f "$@" || python3 "$(ARCADE_SOURCE)/tools/assets/build_program_image.py" --output "$@"

# RAM snapshots the asset tools read. Set one of these variables to use
# another snapshot, such as one captured in MAME; ARCADE_CANYON_RAM and
# ARCADE_REACTOR_RAM also take a captured before and after pair.
ARCADE_RAM_DIR := $(ARCADE_BUILD)/ram
ARCADE_RAM_NAMES := main selection canyon reactor stage6 stage7 stage8 stage9
ARCADE_RAM := $(addprefix $(ARCADE_RAM_DIR)/,$(addsuffix .bin,$(ARCADE_RAM_NAMES)))
ARCADE_MAIN_RAM ?= $(ARCADE_RAM_DIR)/main.bin
ARCADE_SELECTION_RAM ?= $(ARCADE_RAM_DIR)/selection.bin
ARCADE_CANYON_RAM ?= $(ARCADE_RAM_DIR)/canyon.bin
ARCADE_REACTOR_RAM ?= $(ARCADE_RAM_DIR)/reactor.bin
ARCADE_STAGE6_RAM ?= $(ARCADE_RAM_DIR)/stage6.bin
ARCADE_STAGE7_RAM ?= $(ARCADE_RAM_DIR)/stage7.bin
ARCADE_STAGE8_RAM ?= $(ARCADE_RAM_DIR)/stage8.bin
ARCADE_STAGE9_RAM ?= $(ARCADE_RAM_DIR)/stage9.bin

$(ARCADE_RAM) &: $(addprefix $(ARCADE_SOURCE)/tools/assets/,build_ram_snapshots.py build_program_image.py) \
    $(ARCADE_PROGRAM) $(wildcard $(ARCADE_DISK))
	python3 "$<" --program "$(ARCADE_PROGRAM)" --disk "$(ARCADE_DISK)" --output "$(ARCADE_RAM_DIR)"

# Tables the asset tools write into the source tree. Git ignores them, and
# core_tables.mk makes them from the RAM snapshots.
ARCADE_CORE_HEADERS := $(addprefix $(ARCADE_SOURCE)/core/generated/,fighter_data.h \
    fighter_stream_data.h fighter_stream_native_cinematics.h hit_effects_data.h hud_data.h)
# The cinematics table the N64 component ROMs use in place of the native one.
ARCADE_COMPACT_CINEMATICS := \
    $(ARCADE_SOURCE)/platform/n64/src/policy/common/core/generated/fighter_cinematics.h
include $(ARCADE_SOURCE)/tools/assets/core_tables.mk
include $(ARCADE_SOURCE)/tools/assets/generated_tables.mk
include $(ARCADE_SOURCE)/tools/assets/portrait_timing.mk
endif
