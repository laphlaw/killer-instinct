ifeq ($(filter grouped-target,$(.FEATURES)),)
$(error N64 build requires GNU Make 4.3 or newer; use gmake n64)
endif
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
# Component ROMs and asset generators. The game is built by mk/playable.mk.
KI_N64_MAKEFILE ?= $(ROOT)/platform/n64/Makefile
OUT := $(ROOT)/build/n64
ifneq ($(CURDIR),$(OUT))
.DEFAULT_GOAL := all
.PHONY: forward all $(MAKECMDGOALS)
all $(MAKECMDGOALS): forward
forward:
	@mkdir -p "$(OUT)"
	$(MAKE) -C "$(OUT)" -f "$(KI_N64_MAKEFILE)" $(or $(MAKECMDGOALS),all)
else
.DEFAULT_GOAL := all
BUILD_DIR := .
SOURCE_DIR := .
N64_MKDFS_ROOT := $(BUILD_DIR)/romfs
# Read-only shared SDK/toolchain; no reference project build is invoked.
include $(ROOT)/platform/n64/mk/sdk.mk
include $(N64_INST)/include/n64.mk
include $(ROOT)/platform/n64/mk/arenas.mk
include $(ROOT)/platform/n64/mk/frontend.mk
include $(ROOT)/platform/n64/mk/warnings.mk
include $(ROOT)/tools/assets/arcade.mk
N64_C_AND_CXX_FLAGS += -L$(N64_LIBDIR)
N64_CFLAGS += -DKI_RECORDS_BACKDROP_EXTERNAL=1 -std=gnu2x -I$(ROOT)/platform/n64/src/policy/common -I$(ROOT) -I$(ROOT)/platform/n64 -fno-fast-math -frounding-math -ffp-contract=off
N64_CFLAGS += $(KI_N64_C_WARNINGS)
N64_CXXFLAGS += -I$(ROOT)/platform/n64/src/policy/common -I$(ROOT) -I$(ROOT)/platform/n64 -Wno-error=sign-compare -Wno-error=misleading-indentation -fno-fast-math -frounding-math -ffp-contract=off
N64_ROM_TITLE := "KI Arcade N64"
N64_ROM_EXPANSIONPAK := required
N64_ROM_SAVETYPE := eeprom16k
N64_ROM_CONTROLLER1 := n64
N64_ROM_CONTROLLER2 := n64
N64_ROM_CONTROLLER3 := none
N64_ROM_CONTROLLER4 := none
AUDIO_ASSETS := $(addprefix $(ROOT)/assets/generated/audio/u,$(addsuffix -l1,10 11 12 13 33 34 35 36))
ASSETS := $(AUDIO_ASSETS) $(ROOT)/assets/generated/glacius/cache.bin $(ROOT)/assets/generated/gym/cache.bin $(ROOT)/assets/generated/catwalk/cache.bin $(addprefix $(ROOT)/assets/generated/,$(addsuffix /cache.bin,temple factory lava castle statue ruins skull street reactor canyon)) $(ROOT)/assets/generated/fighter-stream.bin $(ROOT)/assets/generated/fighter-effects.bin $(ROOT)/assets/generated/hud.bin $(ROOT)/assets/generated/combo.bin $(ROOT)/assets/generated/hit-effects.bin $(addprefix $(ROOT)/assets/generated/,stage8/cache.bin stage8/fall.bin stage8/fall-cache.bin stage7/palette.bin stage9/cache.bin stage9/fall.bin stage9/fall-cache.bin stage6/cache.bin stage6/fall.bin)
SELECTION_ASSETS := $(addprefix $(ROOT)/assets/generated/selection/,selection-art.bin selection-ui.bin selection-frames.bin victory-frames.bin attract-frames.bin ending-frames.bin ending-metadata.bin records-attract.bin)
ROM_ASSETS := $(patsubst $(ROOT)/assets/generated/%,$(N64_MKDFS_ROOT)/%,$(ASSETS)) $(patsubst $(ROOT)/assets/generated/selection/%,$(N64_MKDFS_ROOT)/%,$(SELECTION_ASSETS))
$(ROOT)/assets/generated/stage8/fall-cache.bin: $(ROOT)/platform/n64/tools/build_fall_cache.py $(ROOT)/platform/n64/tools/build_movie_cache.py $(ROOT)/runtime/fall_scene.c $(ROOT)/runtime/fall_scene.h $(ROOT)/runtime/movie.c $(ROOT)/assets/generated/stage8/fall.bin
	python3 $(ROOT)/platform/n64/tools/build_fall_cache.py --stage 8
$(ROOT)/assets/generated/stage9/fall-cache.bin: $(ROOT)/platform/n64/tools/build_fall_cache.py $(ROOT)/platform/n64/tools/build_movie_cache.py $(ROOT)/runtime/fall_scene.c $(ROOT)/runtime/fall_scene.h $(ROOT)/runtime/movie.c $(ROOT)/assets/generated/stage9/fall.bin
	python3 $(ROOT)/platform/n64/tools/build_fall_cache.py --stage 9
# The bundle the game reads, assets.dfs, and its tables. The stage caches and
# selection files come from the shared asset rules (setup.py runs them). The 2025
# narration is packed if it is there; without it the N64 plays the original.
N64_PLAYABLE_OUT := $(ROOT)/assets/generated/n64-playable
PLAYABLE_ASSET_FILES := $(addprefix $(N64_PLAYABLE_OUT)/,assets.dfs audio-vadpcm-bank.h audio_logpcm_table.h \
    reactor_hud_spans_data.h storm_hud_peak_data.h storm_hud_peak_palette.inc thunder_glow_data.h)
PLAYABLE_ASSET_TOOLS := $(addprefix $(ROOT)/platform/n64/tools/packaging/,build_playable_assets.py \
    playable_audio.py playable_hud.py dcs_streams.cpp playable_assets.py playable_assets.json) \
    $(addprefix $(ROOT)/platform/n64/tools/,pack_altar_warp.py pack_canyon_sky.py pack_coliseum_sky.py \
    pack_sky_platform_frames.py pack_thunder_glow.py pack_ultra64_voice.py) \
    $(wildcard $(ROOT)/third_party/dcs/*.cpp $(ROOT)/third_party/dcs/*.h) \
    $(ROOT)/platform/n64/src/audio/boxing_gym_native_audio_pages.h
PLAYABLE_ASSET_INPUTS := $(AUDIO_ASSETS) $(addprefix $(ROOT)/assets/generated/,combo.bin hit-effects.bin hud.bin \
    $(addsuffix /cache.bin,castle factory glacius lava ruins skull statue street catwalk gym temple canyon reactor) \
    $(addsuffix /cache.bin,stage6 stage7 stage8 stage9) $(addsuffix /fall.bin,stage6 stage7 stage8 stage9) \
    stage7/palette.bin stage8/fall-cache.bin stage9/fall-cache.bin) \
    $(addprefix $(ROOT)/assets/generated/selection/,cabinet-title.bin records-attract.bin selection-art.bin \
    selection-ui.bin ending-metadata.bin) \
    $(ARCADE_FIGHTER_BANKS) $(ROOT)/core/generated/hud_data.h $(wildcard $(ROOT)/assets/generated/audio/ultra64-2025.wav)
$(PLAYABLE_ASSET_FILES) &: $(PLAYABLE_ASSET_TOOLS) $(PLAYABLE_ASSET_INPUTS)
	python3 $< --output "$(N64_PLAYABLE_OUT)" --work "$(abspath $(BUILD_DIR))/playable-assets" \
	    --mkasset "$(N64_BINDIR)/mkasset" --mkdfs "$(N64_MKDFS)"
.PHONY: playable-assets
playable-assets: $(PLAYABLE_ASSET_FILES)
UI_OBJECTS := $(addprefix $(BUILD_DIR)/menu_,selection.o selection_art.o session.o records.o records_ui.o movie.o attract.o ending.o cabinet_ui.o)
# Exact factored integer transform; default Mac decoder path stays unchanged.
$(ROOT)/assets/generated/selection/selection-frames.bin: $(ROOT)/platform/n64/tools/build_movie_cache.py $(ROOT)/runtime/movie.c $(ROOT)/runtime/movie.h $(ROOT)/assets/generated/selection/selection-movies.bin
	python3 $(ROOT)/platform/n64/tools/build_movie_cache.py --window-kib 32 --output $@ --work $(ROOT)/build/n64-movie-cache-builder-window32
$(ROOT)/assets/generated/selection/victory-frames.bin: $(ROOT)/platform/n64/tools/build_movie_cache.py $(ROOT)/runtime/movie.c $(ROOT)/runtime/movie.h $(ROOT)/assets/generated/selection/victory-movies.bin
	python3 $(ROOT)/platform/n64/tools/build_movie_cache.py --kind victory --window-kib 32 --output $@ --work $(ROOT)/build/n64-victory-cache-builder-window32
$(ROOT)/assets/generated/selection/attract-frames.bin: $(ROOT)/platform/n64/tools/build_movie_cache.py \
    $(addprefix $(ROOT)/runtime/,attract.c attract.h ultra64_timing.h selection.c selection.h selection_art.c selection_art.h movie.c movie.h) \
    $(addprefix $(ROOT)/build/generated/,attract_data.h attract_overlay_data.h) \
    $(ROOT)/assets/generated/selection/attract-movies.bin
	python3 $(ROOT)/platform/n64/tools/build_movie_cache.py --kind attract --window-kib 32 --output $@ --work $(ROOT)/build/n64-attract-cache-builder-window32
# Full source frames, metadata-only timeline; lossless32KiB SDK target qualified.
$(ROOT)/assets/generated/selection/ending-frames.bin: $(ROOT)/platform/n64/tools/build_movie_cache.py $(ROOT)/runtime/ending.c $(ROOT)/runtime/ending.h $(ROOT)/runtime/movie.c $(ROOT)/build/generated/ending_data.h $(ROOT)/assets/generated/selection/ending-movies.bin
	python3 $(ROOT)/platform/n64/tools/build_movie_cache.py --kind ending --window-kib 32 --output $@ --work $(ROOT)/build/n64-ending-cache-builder-window32
$(ROOT)/assets/generated/selection/ending-metadata.bin: $(ROOT)/platform/n64/tools/prepare_ending_metadata.py $(ROOT)/assets/generated/selection/ending-movies.bin
	python3 $(ROOT)/platform/n64/tools/prepare_ending_metadata.py
$(BUILD_DIR)/menu_session.o: $(PORTRAIT_TIMING)
$(BUILD_DIR)/menu_movie.o: $(ROOT)/runtime/movie.c $(ROOT)/build/generated/victory_audio_data.h
	$(N64_CC) $(N64_CFLAGS) -DKI_MOVIE_FAST_IDCT=1 -MMD -MP -c "$<" -o "$@"
$(BUILD_DIR)/menu_%.o: $(ROOT)/runtime/%.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
$(patsubst $(ROOT)/assets/generated/selection/%,$(N64_MKDFS_ROOT)/%,$(SELECTION_ASSETS)): $(N64_MKDFS_ROOT)/%: $(ROOT)/assets/generated/selection/%
	@mkdir -p $(dir $@)
	cp "$<" "$@"
include $(ROOT)/core/sources.mk
C_SOURCES := $(CORE_SOURCES)
OBJECTS := $(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(CORE_NAMES)) arcade_ai.o)
$(OBJECTS): $(ROOT)/platform/n64/Makefile
# Make the core tables before compiling; the .d files track later changes.
$(OBJECTS): | $(ARCADE_CORE_HEADERS) $(ARCADE_COMPACT_CINEMATICS)
$(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(filter cpu_ai%,$(CORE_NAMES)))) $(BUILD_DIR)/arcade_ai.o: N64_CFLAGS += -Os

$(BUILD_DIR)/cpu_ai_data.o: $(ROOT)/build/generated/cpu_ai_data.h
$(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(filter-out fighters,$(CORE_NAMES)))): $(BUILD_DIR)/%.o: %.c
	$(N64_CC) $(N64_CFLAGS) -Dlrintf=ki_n64_lrintf -MMD -MP -c -o $@ $<
$(BUILD_DIR)/assets.o: $(ROOT)/platform/n64/src/io/assets_sd.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/%.o: %.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(BUILD_DIR)/projected_stage_shared.o: $(ROOT)/runtime/projected_stage.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
$(BUILD_DIR)/fall_scene_shared.o: $(ROOT)/runtime/fall_scene.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
$(BUILD_DIR)/arcade_ai.o: N64_CFLAGS += -I$(ROOT)/core
$(BUILD_DIR)/arcade_ai.o: $(ROOT)/platform/n64/src/runtime/arcade_ai.c $(ROOT)/runtime/arcade_ai.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
# Exact consume after bounded immutable Huffman lookahead; Mac defaults unchanged.
$(BUILD_DIR)/DCSDecoderNative.o: N64_CXXFLAGS += -DKI_DCS_HUFF_CONSUME=1 -DKI_DCS_FFT_TRIVIAL=1 -DKI_DCS_RSP_IFFT=1
$(BUILD_DIR)/DCSDecoder.o $(BUILD_DIR)/DCSDecoderNative.o: $(BUILD_DIR)/%.o: $(ROOT)/third_party/dcs/%.cpp
	$(N64_CXX) $(N64_CXXFLAGS) -MMD -MP -c "$<" -o "$@"
all: fixed-stage-check movie-frame-cache-check media-frame-cache-check
$(BUILD_DIR)/records_compact.o: $(ROOT)/platform/n64/src/io/records_compact.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
.PHONY: records-split-check
records-split-check: ki-records-split-check.z64
ki-records-split-check.z64: N64_ROM_TITLE := "KI Split Save Check"
$(BUILD_DIR)/ki-records-split-check.elf: $(BUILD_DIR)/records-split-check.o $(BUILD_DIR)/records_split_io.o $(BUILD_DIR)/records_split.o $(BUILD_DIR)/records_compact.o $(BUILD_DIR)/menu_records.o
$(BUILD_DIR)/records-split-check.o: $(ROOT)/platform/n64/tests/hardware/records-split-check.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
$(BUILD_DIR)/records_split_io.o: $(ROOT)/platform/n64/src/io/records_store.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
$(BUILD_DIR)/records_split.o: $(ROOT)/platform/n64/src/io/records_split.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
pi-check: ki-pi-check.z64
ki-pi-check.z64: $(BUILD_DIR)/ki-compat.dfs
$(BUILD_DIR)/ki-pi-check.elf: $(BUILD_DIR)/pi-check.o
$(BUILD_DIR)/pi-check.o: $(ROOT)/platform/n64/tests/hardware/pi-check.c
	$(N64_CC) $(N64_CFLAGS) -MMD -c -o $@ $<
stage-check: ki-stage-check.z64
stage-opt-check: ki-stage-opt-check.z64
ki-stage-opt-check.z64: $(BUILD_DIR)/ki-compat.dfs
$(BUILD_DIR)/ki-stage-opt-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/stage-check.o $(BUILD_DIR)/stage-opt.o $(BUILD_DIR)/stage_decode_rsp.o $(BUILD_DIR)/rsp_stage_decode.o
$(BUILD_DIR)/stage-opt.o: $(ROOT)/platform/n64/tests/arenas/stage-opt.c
	$(N64_CC) $(N64_CFLAGS) -MMD -c -o $@ $<
ki-stage-check.z64: $(BUILD_DIR)/ki-compat.dfs
$(BUILD_DIR)/ki-stage-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/stage-check.o $(BUILD_DIR)/flat_stage.o $(BUILD_DIR)/stage_decode_rsp.o $(BUILD_DIR)/rsp_stage_decode.o
$(BUILD_DIR)/stage-check.o: $(ROOT)/platform/n64/tests/arenas/stage-check.c
	$(N64_CC) $(N64_CFLAGS) -MMD -c -o $@ $<
$(BUILD_DIR)/ki-compat.dfs: $(ROM_ASSETS) $(ROOT)/platform/n64/Makefile $(ROOT)/platform/n64/tools/stage_romfs.py
	python3 $(ROOT)/platform/n64/tools/stage_romfs.py --report $(BUILD_DIR)/romfs-stage.json $(N64_MKDFS_ROOT) $(ROM_ASSETS)
	$(N64_MKDFS) $@ $(N64_MKDFS_ROOT)
$(N64_MKDFS_ROOT)/%: $(ROOT)/assets/generated/%
	@mkdir -p $(dir $@)
	cp "$<" "$@"
clean:
	rm -f *.o *.d *.elf *.elf.* *.dfs *.z64
	rm -f ultra64.externs ultra64.map ultra64.msym
	rm -rf romfs fx-romfs opening-obj opening-elf opening-root opening-t3d
include $(ROOT)/platform/n64/mk/dependencies.mk
.PHONY: all clean stage-check stage-opt-check pi-check

# Fighter data from the main RAM snapshot (tools/assets/arcade.mk). The core
# tables come from tools/assets/core_tables.mk.
assets: $(ARCADE_CORE_HEADERS) $(ARCADE_COMPACT_CINEMATICS)
# This runs the same tool as the core tables rule, so it waits for that rule.
$(ROOT)/assets/generated/fighter-stream.bin $(ROOT)/assets/generated/fighter-effects.bin &: $(ROOT)/tools/assets/build_fighter_stream.py $(ROOT)/tools/assets/decode_fighters.py $(ROOT)/tools/assets/inventory_character.py $(ARCADE_MAIN_RAM) | $(ROOT)/core/generated/fighter_stream_data.h
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)" --disk "$(ARCADE_DISK)"
$(BUILD_DIR)/fighters.o $(BUILD_DIR)/fighters-scalar.o: $(ROOT)/core/generated/fighter_stream_data.h
assets: $(ASSETS)
.PHONY: assets

$(BUILD_DIR)/combat.o: $(ROOT)/build/generated/combat_data.h
assets: $(ROOT)/build/generated/combat_data.h

$(BUILD_DIR)/hud.o: $(ROOT)/core/generated/hud_data.h

hud-check: ki-hud-check.z64
ki-hud-check.z64: $(BUILD_DIR)/ki-compat.dfs
$(BUILD_DIR)/ki-hud-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/hud-check.o $(BUILD_DIR)/hud.o
$(BUILD_DIR)/hud-check.o: $(ROOT)/platform/n64/tests/render/hud-check.c
	$(N64_CC) $(N64_CFLAGS) -MMD -c -o $@ $<
.PHONY: hud-check

$(BUILD_DIR)/hit_effects.o: $(ROOT)/core/generated/hit_effects_data.h

$(BUILD_DIR)/commands.o: $(ROOT)/build/generated/command_data.h
# Canonical input/state comparison uses the same replay driver on host and N64.
include $(ROOT)/platform/n64/tests/replay.mk
core-check: ki-core-check.z64
ki-core-check.z64: $(BUILD_DIR)/core-check.dfs
$(BUILD_DIR)/ki-core-check.elf: $(REPLAY_OBJECTS) $(BUILD_DIR)/core-replay.o
$(BUILD_DIR)/core-replay.o: $(ROOT)/platform/n64/tests/runtime/core-replay.c $(ROOT)/platform/n64/src/runtime/runtime.h
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c -o $@ $<
$(BUILD_DIR)/core-check.dfs: $(BUILD_DIR)/core-replay-expected.bin $(ROOT)/assets/generated/hit-effects.bin
	@mkdir -p $(BUILD_DIR)/core-romfs
	cp $^ $(BUILD_DIR)/core-romfs/
	$(N64_MKDFS) $@ $(BUILD_DIR)/core-romfs
.PHONY: core-check

# Extended target arithmetic: original replay plus every character on both ports.
core-roster-check: ki-core-roster-check.z64
ki-core-roster-check.z64: $(BUILD_DIR)/core-roster.dfs
$(BUILD_DIR)/ki-core-roster-check.elf: $(REPLAY_OBJECTS) $(BUILD_DIR)/core-roster-replay.o
$(BUILD_DIR)/core-roster-replay.o: $(ROOT)/platform/n64/tests/runtime/core-replay.c $(ROOT)/platform/n64/src/runtime/runtime.h
	$(N64_CC) $(N64_CFLAGS) -DKI_CORE_ROSTER_CHECK -MMD -c -o $@ $<
$(BUILD_DIR)/core-roster.dfs: $(BUILD_DIR)/n4-core-roster-expected.bin $(ROOT)/assets/generated/hit-effects.bin
	@mkdir -p $(BUILD_DIR)/core-roster-romfs
	cp $^ $(BUILD_DIR)/core-roster-romfs/
	$(N64_MKDFS) $@ $(BUILD_DIR)/core-roster-romfs
.PHONY: core-roster-check

gym-stage-check: ki-gym-stage-check.z64
ki-gym-stage-check.z64: $(BUILD_DIR)/ki-compat.dfs
$(BUILD_DIR)/ki-gym-stage-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/gym-stage-check.o $(BUILD_DIR)/flat_stage.o $(BUILD_DIR)/stage_decode_rsp.o $(BUILD_DIR)/rsp_stage_decode.o
$(BUILD_DIR)/gym-stage-check.o: $(ROOT)/platform/n64/tests/arenas/stage-check.c
	$(N64_CC) $(N64_CFLAGS) -DKI_STAGE_CHECK_GYM -MMD -c -o $@ $<
core-gym-check: ki-core-gym-check.z64
ki-core-gym-check.z64: $(BUILD_DIR)/core-gym.dfs
$(BUILD_DIR)/ki-core-gym-check.elf: $(REPLAY_OBJECTS) $(BUILD_DIR)/core-gym-replay.o
$(BUILD_DIR)/core-gym-replay.o: $(ROOT)/platform/n64/tests/runtime/core-replay.c $(ROOT)/platform/n64/src/runtime/runtime.h
	$(N64_CC) $(N64_CFLAGS) -DKI_CORE_ROSTER_CHECK -DKI_CORE_GYM_CHECK -MMD -c -o $@ $<
$(BUILD_DIR)/core-gym.dfs: $(BUILD_DIR)/n4-gym-core-expected.bin $(ROOT)/assets/generated/hit-effects.bin
	@mkdir -p $(BUILD_DIR)/core-gym-romfs
	cp $^ $(BUILD_DIR)/core-gym-romfs/
	$(N64_MKDFS) $@ $(BUILD_DIR)/core-gym-romfs
.PHONY: gym-stage-check core-gym-check

# Catwalk15 uses the same exact flat-stage decoder and source-format oracle.
catwalk-stage-check: ki-catwalk-stage-check.z64
ki-catwalk-stage-check.z64: $(BUILD_DIR)/ki-compat.dfs
$(BUILD_DIR)/ki-catwalk-stage-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/industrial-warehouse-stage-check.o $(BUILD_DIR)/flat_stage.o $(BUILD_DIR)/stage_decode_rsp.o $(BUILD_DIR)/rsp_stage_decode.o
$(BUILD_DIR)/industrial-warehouse-stage-check.o: $(ROOT)/platform/n64/tests/arenas/industrial-warehouse-stage-check.c $(ROOT)/platform/n64/src/arenas/arena_catalog.h
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c -o $@ $<
core-catwalk-check: ki-core-catwalk-check.z64
ki-core-catwalk-check.z64: $(BUILD_DIR)/core-catwalk.dfs
$(BUILD_DIR)/ki-core-catwalk-check.elf: $(REPLAY_OBJECTS) $(BUILD_DIR)/core-catwalk-replay.o
$(BUILD_DIR)/core-catwalk-replay.o: $(ROOT)/platform/n64/tests/runtime/core-replay.c $(ROOT)/platform/n64/src/runtime/runtime.h
	$(N64_CC) $(N64_CFLAGS) -DKI_CORE_CATWALK_CHECK -MMD -MP -c -o $@ $<
$(BUILD_DIR)/core-catwalk.dfs: $(BUILD_DIR)/n4-catwalk-core-expected.bin $(ROOT)/assets/generated/hit-effects.bin
	@mkdir -p $(BUILD_DIR)/core-catwalk-romfs
	cp $^ $(BUILD_DIR)/core-catwalk-romfs/
	$(N64_MKDFS) $@ $(BUILD_DIR)/core-catwalk-romfs
.PHONY: catwalk-stage-check core-catwalk-check

# Same source-format fixture visits all five new fixed KIGCv2 banks.
fixed-stage-check: ki-fixed-stage-check.z64
FIXED_BANKS := $(addsuffix /cache.bin,temple factory lava castle statue)
FIXED_ROMFS := $(BUILD_DIR)/fixed-stage-romfs
ki-fixed-stage-check.z64: $(BUILD_DIR)/fixed-stage.dfs
$(BUILD_DIR)/fixed-stage.dfs: $(addprefix $(FIXED_ROMFS)/,$(FIXED_BANKS))
	$(N64_MKDFS) $@ $(FIXED_ROMFS)
$(FIXED_ROMFS)/%: $(ROOT)/assets/generated/%
	@mkdir -p $(dir $@)
	cp "$<" "$@"
$(BUILD_DIR)/ki-fixed-stage-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/fixed-stage-check.o $(BUILD_DIR)/flat_stage.o $(BUILD_DIR)/stage_decode_rsp.o $(BUILD_DIR)/rsp_stage_decode.o
$(BUILD_DIR)/fixed-stage-check.o: $(ROOT)/platform/n64/tests/arenas/fixed-stage-check.c $(ROOT)/platform/n64/src/arenas/arena_catalog.h
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c -o $@ $<
core-fixed-check: ki-core-fixed-check.z64
ki-core-fixed-check.z64: $(BUILD_DIR)/core-fixed.dfs
$(BUILD_DIR)/ki-core-fixed-check.elf: $(REPLAY_OBJECTS) $(BUILD_DIR)/core-fixed-replay.o
$(BUILD_DIR)/core-fixed-replay.o: $(ROOT)/platform/n64/tests/runtime/core-replay.c $(ROOT)/platform/n64/src/runtime/runtime.h
	$(N64_CC) $(N64_CFLAGS) -DKI_CORE_FIXED_CHECK -MMD -MP -c -o $@ $<
$(BUILD_DIR)/core-fixed.dfs: $(BUILD_DIR)/n4-fixed-core-expected.bin $(ROOT)/assets/generated/hit-effects.bin
	@mkdir -p $(BUILD_DIR)/core-fixed-romfs
	cp $^ $(BUILD_DIR)/core-fixed-romfs/
	$(N64_MKDFS) $@ $(BUILD_DIR)/core-fixed-romfs
.PHONY: fixed-stage-check core-fixed-check

# Variable banks retain all descriptors; fixture includes stage.c for raw Ruins90.
variable-stage-check: ki-variable-stage-check.z64
ki-variable-stage-check.z64: $(BUILD_DIR)/ki-compat.dfs
$(BUILD_DIR)/ki-variable-stage-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/variable-stage-check.o $(BUILD_DIR)/stage_decode_rsp.o $(BUILD_DIR)/rsp_stage_decode.o
$(BUILD_DIR)/variable-stage-check.o: $(ROOT)/platform/n64/tests/arenas/variable-stage-check.c $(ROOT)/platform/n64/src/arenas/flat/flat_stage.c $(ROOT)/platform/n64/src/arenas/arena_catalog.h
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c -o $@ $<
core-variable-check: ki-core-variable-check.z64
ki-core-variable-check.z64: $(BUILD_DIR)/core-variable.dfs
$(BUILD_DIR)/ki-core-variable-check.elf: $(REPLAY_OBJECTS) $(BUILD_DIR)/core-variable-replay.o
$(BUILD_DIR)/core-variable-replay.o: $(ROOT)/platform/n64/tests/runtime/core-replay.c $(ROOT)/platform/n64/src/runtime/runtime.h
	$(N64_CC) $(N64_CFLAGS) -DKI_CORE_VARIABLE_CHECK -MMD -MP -c -o $@ $<
$(BUILD_DIR)/core-variable.dfs: $(BUILD_DIR)/n4-variable-core-expected.bin $(ROOT)/assets/generated/hit-effects.bin
	@mkdir -p $(BUILD_DIR)/core-variable-romfs
	cp $^ $(BUILD_DIR)/core-variable-romfs/
	$(N64_MKDFS) $@ $(BUILD_DIR)/core-variable-romfs
.PHONY: variable-stage-check core-variable-check

# Isolated production SDK movie-cache decoder, no game/frontend/audio runtime.
movie-frame-cache-check: ki-movie-frame-cache-check.z64
ki-movie-frame-cache-check.z64: $(BUILD_DIR)/movie-frame-cache-check.dfs
$(BUILD_DIR)/ki-movie-frame-cache-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/movie_frames.o $(BUILD_DIR)/movie-frame-cache-check.o
$(BUILD_DIR)/movie-frame-cache-check.o: $(ROOT)/platform/n64/tests/frontend/movie-frame-cache-check.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c -o $@ $<
$(BUILD_DIR)/movie-frame-cache-check.dfs: $(ROOT)/assets/generated/selection/selection-frames.bin
	@mkdir -p $(BUILD_DIR)/movie-frame-cache-romfs
	cp "$<" $(BUILD_DIR)/movie-frame-cache-romfs/selection-frames.bin
	$(N64_MKDFS) $@ $(BUILD_DIR)/movie-frame-cache-romfs
.PHONY: movie-frame-cache-check

# Isolated generic full-frame reader; victory624 original frames, no frontend.
media-frame-cache-check: ki-media-frame-cache-check.z64
ki-media-frame-cache-check.z64: $(BUILD_DIR)/media-frame-cache-check.dfs
$(BUILD_DIR)/ki-media-frame-cache-check.elf: $(BUILD_DIR)/assets.o $(BUILD_DIR)/media_frames.o $(BUILD_DIR)/media_lz4.o $(BUILD_DIR)/media-frame-cache-check.o
$(BUILD_DIR)/media-frame-cache-check.o: $(ROOT)/platform/n64/tests/frontend/media-frame-cache-check.c $(ROOT)/runtime/movie.h
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c -o $@ $<
$(BUILD_DIR)/media-frame-cache-check.dfs: $(ROOT)/assets/generated/selection/victory-frames.bin
	@mkdir -p $(BUILD_DIR)/media-frame-cache-romfs
	cp "$<" $(BUILD_DIR)/media-frame-cache-romfs/victory-frames.bin
	$(N64_MKDFS) $@ $(BUILD_DIR)/media-frame-cache-romfs
.PHONY: media-frame-cache-check

# Retained UI scratch ownership; no gameplay state conditioning.
media-workspace-check: ki-media-workspace-check.z64
ki-media-workspace-check.z64: $(BUILD_DIR)/ki-compat.dfs
$(BUILD_DIR)/ki-media-workspace-check.elf: $(BUILD_DIR)/media-workspace-check.o $(BUILD_DIR)/media_frames.o $(BUILD_DIR)/media_lz4.o $(BUILD_DIR)/assets.o
$(BUILD_DIR)/media-workspace-check.o: $(ROOT)/platform/n64/tests/frontend/media-workspace-check.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c "$<" -o "$@"
.PHONY: media-workspace-check

# Loop the game's Ultra 64 module without the rest of the cartridge.
N64 := $(ROOT)/platform/n64
OPENING_LOGOS := ultra
include $(N64)/mk/logo3d.mk
.PHONY: ultra-logo
ultra-logo: ultra64.z64
ultra64.z64: N64_ROM_TITLE := "Ultra 64"
ultra64.z64: N64_ROM_SAVETYPE := none
ultra64.z64: ultra64.dfs ultra64.msym
ultra64.dfs: $(OPENING_DSOS)
	$(N64_MKDFS) $@ opening-root
ultra64.externs: $(OPENING_DSOS)
ultra64.msym: ultra64.elf ultra64.externs
ultra64.elf: ultra-logo-test.o $(T3D_DIR)/build/libt3d.a ultra64.externs
ultra-logo-test.o: $(N64)/tests/frontend/ultra-logo-test.c $(OPENING_MEDIA)/ultra64hd_logo3d.h
	$(N64_CC) $(N64_CFLAGS) -I$(OPENING_MEDIA) -MMD -MP -c $< -o $@

endif

$(BUILD_DIR)/fighter_body_texture.o: $(ROOT)/platform/n64/src/render/fighters/fighter_body_texture.c $(ROOT)/platform/n64/src/render/fighters/fighter_body_texture.h $(ROOT)/core/fighter_body.h
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -fstack-usage -c $< -o $@
$(BUILD_DIR)/fighter_body_rdp.o: $(ROOT)/platform/n64/src/render/fighters/fighter_body_rdp.c $(ROOT)/platform/n64/src/render/fighters/fighter_body_texture.h $(ROOT)/core/fighter_body.h
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -fstack-usage -c $< -o $@

# Exact eight-lane IFFT; source CPU fallback remains default for other platforms.
$(BUILD_DIR)/audio_ifft_rsp.o: $(ROOT)/platform/n64/src/audio/audio_ifft_rsp.c
	$(N64_CC) $(N64_CFLAGS) -MMD -MP -c $< -o $@
$(ROOT)/platform/n64/src/audio/audio_ifft_plan.inc: $(ROOT)/third_party/dcs/DCSDecoderNative.cpp $(ROOT)/platform/n64/tools/build_audio_ifft_plan.py
	python3 $(ROOT)/platform/n64/tools/build_audio_ifft_plan.py --output $@
$(BUILD_DIR)/rsp_audio_ifft.o: $(ROOT)/platform/n64/src/audio/audio_ifft_plan.inc

