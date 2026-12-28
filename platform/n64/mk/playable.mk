# This is the full playable cartridge. The individual diagnostics use their own profiles.
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
N64 := $(ROOT)/platform/n64
N64_PLAYABLE_ASSETS ?= $(ROOT)/assets/generated/n64-playable
ASSETS := $(abspath $(N64_PLAYABLE_ASSETS))
BUILD_DIR := .
SOURCE_DIR := .
DCS := $(N64)/third_party/dcs
include $(N64)/mk/sdk.mk
include $(N64_INST)/include/n64.mk
include $(N64)/mk/arenas.mk
include $(N64)/mk/warnings.mk
include $(ROOT)/tools/assets/arcade.mk
include $(N64)/mk/shadow_trails.mk
# RSP object symbols follow the local output basename. Use only the explicit
# variant copies below, even when a compatibility source has that same name.
vpath %.S
# Use denser boot-ELF compression to fit the SummerCart menu limit.
N64_ROM_ELFCOMPRESS := 3
ROM := Killer-Instinct
GAME_ROMS := $(ROM).z64 $(ROM)-ED-v2.5.z64
PLAYABLE_DFS := cart64-fmv.dfs
N64_FMV_CATALOG ?= $(N64)/tools/packaging/cart64_fmv_catalog.json
N64_FMV_STREAMS ?= $(ROOT)/build/n64-media/streams
N64_FMV_ATTRACT_MPEG1 ?= $(ROOT)/build/n64-media/attract-mpeg1
N64_FMV_VERSUS_MPEG1 ?= $(ROOT)/build/n64-media/versus-mpeg1
N64_ROM_TITLE := "Killer Instinct"
N64_ROM_EXPANSIONPAK := required
N64_ROM_SAVETYPE := eeprom16k
N64_ROM_CONTROLLER1 := n64
N64_ROM_CONTROLLER2 := n64

# The SDK and platform set floating-point flags independently for each language.
N64_C_AND_CXX_FLAGS += -L$(N64_LIBDIR)
# Includes name files from the repository root. The policy folders come first, so a
# header they hold replaces the one at the same path. $(N64) selects ki_platform.h, and
# $(ASSETS) and the build directory hold generated headers.
INCLUDES := $(addprefix $(N64)/src/policy/,game common) $(ROOT) $(N64) $(ASSETS)
FLOAT_FLAGS := -fno-fast-math -frounding-math -ffp-contract=off
# Keep assertion paths independent of checkout depth. Long absolute paths in
# the linked image can consume the heap margin needed for the resident audio.
SOURCE_PATH_FLAG := "-fmacro-prefix-map=$(ROOT)/=" "-fmacro-prefix-map=$(ROOT)/platform/n64/src/=" "-fmacro-prefix-map=$(ROOT)/core/=" \
    "-fmacro-prefix-map=$(ROOT)/runtime/=" "-fmacro-prefix-map=$(ROOT)/platform/n64/src/policy/game/=" \
    "-fmacro-prefix-map=$(ROOT)/platform/n64/third_party/="
N64_CFLAGS += -std=gnu2x $(addprefix -I,$(INCLUDES)) $(FLOAT_FLAGS) $(SOURCE_PATH_FLAG)
N64_CXXFLAGS += -I$(DCS) $(addprefix -I,$(INCLUDES)) -I$(ROOT)/third_party/dcs \
    $(FLOAT_FLAGS) $(SOURCE_PATH_FLAG)
# Report warnings in the decoder's headers as the decoder itself does, not as
# the game's files that include them do.
KI_N64_CXX_WARNINGS += -isystem $(DCS) -isystem $(ROOT)/third_party/dcs
N64_LDFLAGS += --wrap=ki_projected_screen6_background --wrap=ki_projected_screen8_background \
    --wrap=ki_layered_objects --wrap=ki_layered_panorama --wrap=ki_fighters_flash --wrap=ki_coliseum_compose \
    --wrap=usb_write --wrap=memalign --wrap=__inspector_assertion \
    --wrap=audio_write_begin --wrap=audio_write_end --wrap=audio_close \
    --wrap=rspq_overlay_register --wrap=rspq_overlay_register_static \
    --wrap=rspq_overlay_unregister --wrap=rspq_close
RSPASFLAGS += -I$(ASSETS) -I$(ROOT)
N64_LDFLAGS += --wrap=malloc_uncached --wrap=free_uncached
include $(N64)/mk/profiles/game.mk
include $(N64)/mk/profiles/diagnostics.mk

.DEFAULT_GOAL := all
.PHONY: all
all: $(ROM).z64
.DELETE_ON_ERROR:

# Reserve the SummerCart menu log page when laying out the ROM.
ROM_PACKER := $(N64)/tools/packaging/pack_game_rom.py
$(ROM)-ED-v2.5.z64: private CART_FLAGS := --everdrive-v25
$(GAME_ROMS): $(ROM).elf.stripped $(PLAYABLE_DFS) $(ROM_PACKER) $(N64_TOOLFILES) $(N64)/mk/playable.mk
	python3 $(ROM_PACKER) "$@" "$(ROM).elf" "$(PLAYABLE_DFS)" "$(N64_BINDIR)" $(CART_FLAGS) \
	    $(addprefix --extra=,$(N64_TOOLFILES) $(OPENING_FILES)) $(OPENING_PACK_FLAGS) \
	    --header-flags $(N64_TOOLFLAGS) --save-flags $(N64_ED64ROMCONFIGFLAGS)

$(ROM).elf.stripped: $(ROM).elf $(N64)/mk/playable.mk
	cp "$<" "$@"
	$(N64_STRIP) -s "$@"
	$(N64_ELFCOMPRESS) -o $(dir $@) -c $(N64_ROM_ELFCOMPRESS) "$@"

ASSET_TOOL := $(N64)/tools/packaging/playable_assets.py
ASSET_FILES := assets.dfs audio-vadpcm-bank.h audio_logpcm_table.h reactor_hud_spans_data.h \
    storm_hud_peak_data.h storm_hud_peak_palette.inc thunder_glow_data.h
.playable-assets: $(addprefix $(ASSETS)/,$(ASSET_FILES)) $(ASSET_TOOL) $(N64)/tools/packaging/playable_assets.json
	python3 $(ASSET_TOOL) "$(ASSETS)"
	@touch $@
$(GAME_ROMS): | .playable-assets
CART_PACKER := $(N64)/tools/packaging/cart64_fmv.py
CART_PACKER_INPUTS := $(CART_PACKER) $(N64)/tools/packaging/pack_stage_views.py $(N64)/tools/packaging/pack_sky_fall.py $(N64)/tools/packaging/title_storm.py
# The fighter banks and the core tables come from tools/assets/core_tables.mk.
FIGHTER_BANKS := $(ROOT)/build/fighter-stream-evidence
FIGHTER_BANK_FILES := $(ARCADE_FIGHTER_BANKS)
FIGHTER_TABLES := $(addprefix $(ROOT)/core/generated/,fighter_stream_data.h fighter_stream_native_cinematics.h)
CARTRIDGE_CINEMATICS_HEADER := cartridge_cinematics.h
CART_PACKER_INPUTS += $(addprefix $(N64)/tools/packaging/,arena_storage.py cartridge_cinematics.py) $(FIGHTER_TABLES)
CART_PACKER_INPUTS += $(N64)/tools/packaging/playable_audio.py $(N64)/src/audio/boxing_gym_native_audio_pages.h
CART_PACKER_INPUTS += $(N64)/tools/packaging/fighter_pages.py $(ROOT)/tools/verify/audit_cinematic_coverage.py \
    $(addprefix $(ROOT)/build/generated/,combat_data.h command_data.h)
N64_CFLAGS += -I$(CURDIR)
EYEDOL_VICTORY := victory-10.m1v
eyedol-victory-frames.bin: $(ARCADE_SELECTION)/victory-movies.bin $(ROOT)/build/generated/victory_audio_data.h \
    $(ROOT)/runtime/movie.c $(ROOT)/runtime/movie.h $(N64)/tools/build_movie_cache.py
	python3 $(N64)/tools/build_movie_cache.py --kind eyedol-victory --source "$<" \
	    --output "$@" --work "$(CURDIR)/eyedol-victory-cache"
$(EYEDOL_VICTORY): eyedol-victory-frames.bin $(N64_FMV_CATALOG) $(N64)/tools/packaging/encode_cart64_fmv.py
	python3 $(N64)/tools/packaging/encode_cart64_fmv.py --eyedol-victory --frames "$(CURDIR)" \
	    --catalog "$(N64_FMV_CATALOG)" --output "$(CURDIR)"

CART_MPEG_DIRECTORIES := $(N64_FMV_ATTRACT_MPEG1) $(N64_FMV_VERSUS_MPEG1)
ENDING_MEDIA := $(addprefix $(N64_FMV_STREAMS)/,ending-35.h264 ending-36.h264 ending-37.h264 ending-metadata.bin)
# A configured library is required for this developer's playable builds.
N64_ANNOUNCER_DIR ?= $(shell git -C "$(ROOT)" config --path --get kiport.n64AnnouncerDir)
ifneq ($(strip $(N64_ANNOUNCER_DIR)),)
ULTRA_COMBO_WAV := $(N64_ANNOUNCER_DIR)/ultra-combo.wav
COMBO_BREAKER_WAV := $(N64_ANNOUNCER_DIR)/combo-breaker.wav
else
ULTRA_COMBO_WAV := $(wildcard $(ROOT)/assets/generated/audio/ultra-combo.wav)
COMBO_BREAKER_WAV := $(wildcard $(ROOT)/assets/generated/audio/combo-breaker.wav)
endif
ifneq ($(strip $(N64_MUSIC_DIR)),)
ALT_SELECT := $(wildcard $(N64_MUSIC_DIR)/alt-select.wav)
ALT_CREDITS := $(wildcard $(N64_MUSIC_DIR)/alt-credits.wav)
endif
ifneq ($(strip $(ALT_SELECT) $(ALT_CREDITS)),)
audio.o ultra64_voice.o frontend.o audio_vadpcm.o: LOCAL_FLAGS += -DKI_N64_ALT_MUSIC=1
MUSIC_BANK := music-bank.h
audio_vadpcm.o: LOCAL_FLAGS += -iquote $(CURDIR)
endif
# Repack when an optional recording is added or removed.
.PHONY: check-combo-voice-sources
.combo-voice-sources: check-combo-voice-sources
	@set -eu; tmp=$$(mktemp "$@.XXXXXX"); \
	    trap 'rm -f "$$tmp"' 0; \
	    printf '%s\n' "$(ULTRA_COMBO_WAV)" "$(COMBO_BREAKER_WAV)" "$(ALT_SELECT)" "$(ALT_CREDITS)" > "$$tmp"; \
	    if ! cmp -s "$$tmp" "$@"; then mv "$$tmp" "$@"; fi
$(PLAYABLE_DFS) $(CARTRIDGE_CINEMATICS_HEADER) gym_audio_blocks.h $(MUSIC_BANK) &: $(N64_FINISHER_REPLAYS) $(CART_PACKER_INPUTS) $(ASSETS)/assets.dfs $(FIGHTER_BANK_FILES) $(N64_FMV_CATALOG) $(wildcard $(N64_FMV_STREAMS)/*.h264) $(ENDING_MEDIA) $(EYEDOL_VICTORY) $(wildcard $(addsuffix /*.m1v,$(CART_MPEG_DIRECTORIES))) .combo-voice-sources $(ULTRA_COMBO_WAV) $(COMBO_BREAKER_WAV) $(ALT_SELECT) $(ALT_CREDITS)
	python3 $(CART_PACKER) --assets "$(ASSETS)/assets.dfs" --catalog "$(N64_FMV_CATALOG)" \
	    --streams "$(N64_FMV_STREAMS)" --eyedol-victory "$(EYEDOL_VICTORY)" --fighter-banks "$(FIGHTER_BANKS)" --output "$(PLAYABLE_DFS)" \
	    --mkasset "$(N64_BINDIR)/mkasset" --mkdfs "$(N64_MKDFS)" \
	    --cartridge-cinematics "$(CARTRIDGE_CINEMATICS_HEADER)" --attract-mpeg1 "$(N64_FMV_ATTRACT_MPEG1)" \
	    --opening "$(CURDIR)/opening-root" --versus-mpeg1 "$(N64_FMV_VERSUS_MPEG1)" \
	    $(if $(ALT_SELECT),--alt-select "$(ALT_SELECT)") \
	    $(if $(ALT_CREDITS),--alt-credits "$(ALT_CREDITS)") \
	    $(if $(ULTRA_COMBO_WAV),--ultra-combo "$(ULTRA_COMBO_WAV)") \
	    $(if $(COMBO_BREAKER_WAV),--combo-breaker "$(COMBO_BREAKER_WAV)") \
		    $(if $(N64_FINISHER_REPLAYS),--finisher-replays "$(N64_FINISHER_REPLAYS)")

# Preserve the measured ELF link order.
OBJECTS := math_compat.o layered_stage_shared.o pitched_copy.o rsp_pitched_copy.o layered_panorama.o object-unroll.o \
    layered_object_source.o fighters.o projected_history.o projected_adapter.o castle_rooftop_adapter.o panorama-rsp.o \
    cpu-panorama.o arena_renderer.o rsp_warehouse_shake_rows.o coliseum_adapter.o main.o coliseum_flash.o hit_effects.o shadow_trails.o effect_options.o \
    frontend.o title_break.o backend.o stage_decode_controls.o hud_controls.o menu_selection_art.o selection_background.o \
    rsp_selection_background.o animation.o character_sound.o character_sound_call.o character_sound_data.o combat.o \
    commands.o cpu_ai.o cpu_ai_controls.o cpu_ai_crouch_pose.o cpu_ai_damage.o cpu_ai_data.o \
    cpu_ai_difficulty.o cpu_ai_engine.o cpu_ai_entry.o cpu_ai_initial.o cpu_ai_interrupt.o cpu_ai_lifecycle.o \
    cpu_ai_native.o cpu_ai_objects.o cpu_ai_policy.o cpu_ai_selector.o cpu_ai_timed.o cpu_ai_vm.o \
    effect_config.o effects.o game.o palette_commands.o simulation.o state.o \
    sky_platform_adapter.o projected_stage_shared.o projected_draw_shared.o fall_scene_shared.o fall_cache.o records_store.o \
    records_frontend.o assets.o fighter_bank.o movie_zstd.o arcade_ai.o DCSDecoder.o \
    rsp_stage_decode.o menu_selection.o menu_session.o menu_records.o menu_records_ui.o menu_movie.o \
    menu_attract.o menu_ending.o player_menu.o practice.o combo_challenges.o fighter_body_texture.o rsp_fighter_body.o audio_ifft_rsp.o rsp_audio_ifft.o \
    chicago_rooftop_adapter.o chicago_rooftop_display.o feedback_region.o render_profile.o render_panorama.o audio.o audio_device.o \
    DCSDecoderNative.o audio_vadpcm.o stage.o sc64_reload.o \
    usb.o cpu_render_controls.o nearest_adapter.o rsp_gather.o background_controls.o rsp_gather_serial.o \
    rsp_original.o rsp_fast.o local_players.o local_selection.o rsp_fighter_half.o rsp_effect_tint.o \
    menu_cabinet_ui.o canyon_sky.o canyon_direct.o canyon_rgba.o projected_rdp.o ultra64_voice.o \
    audio_load.o media_lz4.o sky_platform_packed.o boxing_gym_native_audio.o rsp_canyon_tail.o rsp_coliseum_scenery.o \
    rsp_frame_color_convert.o rsp_hud_combo_flight.o rsp_sky_platform_packed.o rsp_chicago_rooftop_tv.o arcade_cpu.o cart64_movies.o cart64_stage.o cold_assets.o lzma_dec.o
OBJECTS += mpeg1.o $(DIAGNOSTIC_OBJECTS)
OBJECTS += records_compact.o records_split.o
$(ROM).elf: $(or $(PLAYABLE_LINK_OBJECTS),$(OBJECTS))
# The dependency files track changes to these after the first build.
$(or $(PLAYABLE_LINK_OBJECTS),$(OBJECTS)): | $(ARCADE_GENERATED_HEADERS)

# Explicit object/source pairs allow independently compiled render variants.
math_compat.o: $(N64)/src/runtime/math_compat.c
layered_stage_shared.o: $(ROOT)/runtime/layered_stage.c
pitched_copy.o: $(N64)/src/render/display/pitched_copy.c
rsp_pitched_copy.S: $(N64)/src/render/display/rsp_pitched_copy.S
	@cp $< $@
layered_panorama.o: $(N64)/src/arenas/layered/layered_panorama.c
object-unroll.o: $(N64)/src/arenas/layered/layered_objects.c
layered_object_source.o: $(N64)/src/arenas/layered/layered_object_source.c
fighters.o: $(N64)/src/render/fighters/frame_publish.c $(FIGHTER_TABLES)
projected_history.o: $(N64)/src/arenas/projected/projected_history.c
projected_adapter.o: $(N64)/src/arenas/projected/projected_adapter.c
castle_rooftop_adapter.o: $(N64)/src/arenas/castle_rooftop/castle_rooftop_adapter.c
panorama-rsp.o: $(N64)/src/arenas/layered/panorama_rsp.c
cpu-panorama.o: $(N64)/src/arenas/layered/panorama_copy.c
arena_renderer.o: $(N64)/src/arenas/arena_renderer.c
rsp_warehouse_shake_rows.S: $(N64)/src/arenas/flat/rsp_warehouse_shake_rows.S
	@cp $< $@
arena_renderer.o: chicago_rooftop_ultra64_data.h
N64_FMV_ATTRACT_FRAMES_DIR ?= $(ROOT)/assets/generated/selection
chicago_rooftop_ultra64_data.h: $(N64_FMV_ATTRACT_FRAMES_DIR)/attract-frames.bin $(N64)/tools/logo3d/build_chicago_rooftop_ultra64.py $(N64)/tools/logo3d/logo_frames.py
	python3 $(N64)/tools/logo3d/build_chicago_rooftop_ultra64.py --frames "$<" --output "$@"
coliseum_adapter.o: $(N64)/src/arenas/coliseum/coliseum_adapter.c
coliseum_flash.o: $(N64)/src/arenas/coliseum/coliseum_flash.c
arcade_cpu.o: $(N64)/src/runtime/arcade_cpu.c
include $(ROOT)/version.mk
main.o: $(N64)/src/runtime/main.c $(ROOT)/version.mk
main.o: LOCAL_FLAGS += -DKI_VERSION='"$(KI_VERSION)"'
# A diagnostic drives the main loop through its own hook directory.
SESSION_HOOKS ?= $(N64)/src/diagnostics/session
main.o: LOCAL_FLAGS += -iquote $(SESSION_HOOKS)
hit_effects.o: $(ROOT)/core/effects/hit_effects.c
effect_options.o: $(N64)/src/render/effects/effect_options.c
frontend.o: $(N64)/src/frontend/frontend.c
title_break.o: $(N64)/src/frontend/title_break.c
backend.o: $(N64)/src/render/fighters/backend.c
stage_decode_controls.o: $(N64)/src/arenas/flat/stage_decode_controls.c
hud_controls.o: $(N64)/src/render/hud/hud_controls.c arcade_join_prompt.h
arcade_join_prompt.h: $(ROOT)/tools/assets/build_cabinet_prompts.py $(ROOT)/tools/assets/extract_hud.py $(ROOT)/tools/assets/decode_fighters.py $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)" --hud-header "$@"
menu_selection_art.o: $(ROOT)/runtime/selection_art.c
selection_background.o: $(N64)/src/frontend/selection_background.c
rsp_selection_background.S: $(N64)/src/frontend/rsp_selection_background.S
	@cp $< $@
animation.o: $(ROOT)/core/simulation/animation.c
character_sound.o: $(ROOT)/core/audio/character_sound.c
character_sound_call.o: $(ROOT)/core/audio/character_sound_call.c
character_sound_data.o: $(ROOT)/core/audio/character_sound_data.c
combat.o: $(ROOT)/core/combat/combat.c $(FIGHTER_TABLES)
commands.o: $(ROOT)/core/combat/commands.c
cpu_ai.o: $(ROOT)/core/ai/cpu_ai.c
cpu_ai_controls.o: $(ROOT)/core/ai/cpu_ai_controls.c
cpu_ai_crouch_pose.o: $(ROOT)/core/ai/cpu_ai_crouch_pose.c
cpu_ai_damage.o: $(ROOT)/core/ai/cpu_ai_damage.c
cpu_ai_data.o: $(ROOT)/core/ai/cpu_ai_data.c
cpu_ai_difficulty.o: $(ROOT)/core/ai/cpu_ai_difficulty.c
cpu_ai_engine.o: $(ROOT)/core/ai/cpu_ai_engine.c
cpu_ai_entry.o: $(ROOT)/core/ai/cpu_ai_entry.c
cpu_ai_initial.o: $(ROOT)/core/ai/cpu_ai_initial.c
cpu_ai_interrupt.o: $(ROOT)/core/ai/cpu_ai_interrupt.c
cpu_ai_lifecycle.o: $(ROOT)/core/ai/cpu_ai_lifecycle.c
cpu_ai_native.o: $(ROOT)/core/ai/cpu_ai_native.c
cpu_ai_objects.o: $(ROOT)/core/ai/cpu_ai_objects.c
cpu_ai_policy.o: $(ROOT)/core/ai/cpu_ai_policy.c
cpu_ai_selector.o: $(ROOT)/core/ai/cpu_ai_selector.c
cpu_ai_timed.o: $(ROOT)/core/ai/cpu_ai_timed.c
cpu_ai_vm.o: $(ROOT)/core/ai/cpu_ai_vm.c
effect_config.o: $(ROOT)/core/effects/effect_config.c
effects.o: $(ROOT)/core/effects/effects.c
game.o: $(ROOT)/core/game/game.c
palette_commands.o: $(ROOT)/core/render/palette_commands.c
simulation.o: $(ROOT)/core/simulation/simulation.c
state.o: $(ROOT)/core/game/state.c
sky_platform_adapter.o: $(N64)/src/arenas/sky_platform/sky_platform_adapter.c
projected_stage_shared.o: $(ROOT)/runtime/projected_stage.c
projected_draw_shared.o: $(N64)/src/arenas/projected/n64_projected_draw.c
fall_scene_shared.o: $(ROOT)/runtime/fall_scene.c
fall_cache.o: $(N64)/src/arenas/fall_cache.c
records_store.o: $(N64)/src/io/records_store.c
records_compact.o: $(N64)/src/io/records_compact.c
records_split.o: $(N64)/src/io/records_split.c
records_frontend.o: $(N64)/src/frontend/records_frontend.c
assets.o: $(N64)/src/io/assets.c
cold_assets.o: $(N64)/src/io/cold_assets.c
lzma_dec.o: $(N64)/third_party/lzma/LzmaDec.c
cart64_stage.o: $(N64)/src/io/cart64_stage.c
cart64_movies.o: $(N64)/src/frontend/media/cart64_movies.c
movie_zstd.o: $(N64)/src/frontend/media/movie_zstd.c
fighter_bank.o: $(N64)/src/io/fighter_bank.c
arcade_ai.o: $(N64)/src/runtime/arcade_ai.c
DCSDecoder.o: $(DCS)/DCSDecoder.cpp
rsp_stage_decode.S: $(N64)/src/arenas/flat/rsp_stage_decode_grouped.S
	@cp $< $@
menu_selection.o: $(ROOT)/runtime/selection.c
menu_session.o: $(ROOT)/runtime/session.c
menu_records.o: $(ROOT)/runtime/records.c
menu_records_ui.o: $(ROOT)/runtime/records_ui.c
player_menu.o: $(N64)/src/frontend/options/player_menu.c
practice.o: $(ROOT)/runtime/practice.c
combo_challenges.o: LOCAL_FLAGS += -Os
combo_challenges.o: $(ROOT)/runtime/combo_challenges.c
menu_movie.o: $(ROOT)/runtime/movie.c
menu_attract.o: $(ROOT)/runtime/attract.c
menu_ending.o: $(ROOT)/runtime/ending.c
fighter_body_texture.o: $(N64)/src/render/fighters/fighter_body_texture.c
rsp_fighter_body.S: $(N64)/src/render/fighters/rsp_fighter_body.S
	@cp $< $@
audio_ifft_rsp.o: $(N64)/src/audio/audio_ifft_rsp.c
rsp_audio_ifft.S: $(N64)/src/audio/rsp_audio_ifft.S
	@cp $< $@
chicago_rooftop_adapter.o: $(N64)/src/arenas/chicago_rooftop/chicago_rooftop_adapter.c
chicago_rooftop_display.o: $(N64)/src/arenas/chicago_rooftop/chicago_rooftop_display.c
feedback_region.o: $(N64)/src/diagnostics/profiling/feedback_region.c
render_profile.o: $(N64)/src/diagnostics/profiling/render_profile.c
render_panorama.o: $(N64)/src/arenas/layered/render_panorama.c
audio.o: $(N64)/src/audio/audio.cpp
audio_device.o: $(N64)/src/audio/audio_device.c $(LIBDRAGON_SRC)/src/audio.c
audio_handoff_trace.o: $(N64)/src/audio/audio_handoff_trace.c
stage_profile.o effect_profile.o: %.o: $(N64)/src/diagnostics/profiling/%.c
DCSDecoderNative.o: $(DCS)/DCSDecoderNative.cpp
audio_vadpcm.o: $(N64)/src/audio/audio_vadpcm.cpp $(MUSIC_BANK) .combo-voice-sources
stage.o: $(N64)/src/arenas/flat/flat_copy_stage.c
sc64_reload.o: $(N64)/src/io/sc64_reload.c
usb.o: $(N64)/src/io/cart_usb.c
cpu_render_controls.o: $(N64)/src/render/controls/cpu_render_controls.c
nearest_adapter.o: $(N64)/src/arenas/flat/nearest_adapter.c
rsp_gather.S: $(N64)/src/arenas/flat/rsp_gather.S
	@cp $< $@
background_controls.o: $(N64)/src/arenas/flat/background_controls.c
rsp_gather_serial.S: $(N64)/src/arenas/flat/rsp_gather_serial.S
	@cp $< $@
rsp_original.S: $(N64)/src/arenas/flat/rsp_stage_decode.S
	@cp $< $@
rsp_fast.S: $(N64)/src/arenas/flat/rsp_fast.S
	@cp $< $@
local_players.o: $(N64)/src/runtime/local_players.c
local_selection.o: $(N64)/src/frontend/local_selection.c
rsp_fighter_half.S: $(N64)/src/render/fighters/rsp_fighter_half.S
	@cp $< $@
rsp_effect_tint.S: $(N64)/src/render/effects/rsp_effect_tint.S
	@cp $< $@
menu_cabinet_ui.o: $(ROOT)/runtime/cabinet_ui.c
canyon_sky.o: $(N64)/src/arenas/canyon/canyon_sky.c
canyon_direct.o: $(N64)/src/arenas/canyon/canyon_direct.c
canyon_rgba.o: $(N64)/src/arenas/canyon/canyon_rgba.c
projected_rdp.o: $(N64)/src/arenas/projected/projected_rdp.c
ultra64_voice.o: $(N64)/src/audio/ultra64_voice.c
audio_load.o: $(N64)/src/audio/audio_load.c
media_lz4.o: $(N64)/src/frontend/media/media_lz4.S
sky_platform_packed.o: $(N64)/src/arenas/sky_platform/sky_platform_packed.c
boxing_gym_native_audio.o: $(N64)/src/audio/boxing_gym_native_audio.c gym_audio_blocks.h
rsp_canyon_tail.S: $(N64)/src/arenas/canyon/rsp_canyon_tail.S
	@cp $< $@
rsp_coliseum_scenery.S: $(N64)/src/arenas/coliseum/rsp_coliseum_scenery.S
	@cp $< $@
rsp_frame_color_convert.S: $(N64)/src/render/display/rsp_frame_color_convert.S
	@cp $< $@
rsp_hud_combo_flight.S: $(N64)/src/render/hud/rsp_hud_combo_flight.S
	@cp $< $@
rsp_sky_platform_packed.S: $(N64)/src/arenas/sky_platform/rsp_sky_platform_packed.S
	@cp $< $@

rsp_chicago_rooftop_tv.S: $(N64)/src/arenas/chicago_rooftop/rsp_chicago_rooftop_tv.S $(N64)/src/arenas/chicago_rooftop/chicago_rooftop_monitors.h
	@cp $< $@

# The generated sample table and the vendored decoder name headers by folder.
audio.o ultra64_voice.o frontend.o: .combo-voice-sources
audio.o: LOCAL_FLAGS += -I$(ROOT)/core
DCSDecoderNative.o: LOCAL_FLAGS += -I$(N64)/src/audio

include $(N64)/mk/opening.mk
CPP_OBJECTS := audio.o audio_vadpcm.o DCSDecoder.o DCSDecoderNative.o
# Compile the pinned SDK decoder with corrected RSP chroma prediction.
# Keep the patched header beside the local copy of its implementation.
SDK_VIDEO := $(LIBDRAGON_SRC)/src/video
mpeg1/pl_mpeg/pl_mpeg.h: $(SDK_VIDEO)/pl_mpeg/pl_mpeg.h $(N64)/third_party/libdragon/mpeg1-chroma.patch
	@mkdir -p $(@D)
	patch -s -f -F 0 -o "$@" "$<" < "$(word 2,$^)"
mpeg1/mpeg1.c: $(SDK_VIDEO)/mpeg1.c
	@mkdir -p $(@D)
	cp "$<" "$@"
mpeg1.o: mpeg1/mpeg1.c mpeg1/pl_mpeg/pl_mpeg.h
	$(N64_CC) $(N64_CFLAGS) -D__LIBDRAGON_INTERNAL_BUILD -I$(LIBDRAGON_SRC)/src -I$(SDK_VIDEO) -MMD -MP -c $< -o $@

C_OBJECTS := $(filter-out rsp_% $(CPP_OBJECTS) cpu-panorama.o mpeg1.o,$(OBJECTS))
compile_c = $(N64_CC) $(N64_CFLAGS) $(KI_N64_C_WARNINGS) $(addprefix -D,$(OBJECT_DEFINES)) $(OBJECT_OPT) $(LOCAL_FLAGS) -MMD -MP -c $< -o $@
$(C_OBJECTS):
	$(compile_c)
$(CPP_OBJECTS):
	$(N64_CXX) $(N64_CXXFLAGS) $(KI_N64_CXX_WARNINGS) $(addprefix -D,$(OBJECT_DEFINES)) $(OBJECT_OPT) $(LOCAL_FLAGS) -MMD -MP -c $< -o $@
cpu-panorama.o:
	$(compile_c)
	$(N64_OBJCOPY) --redefine-sym=__wrap_ki_projected_screen6_background=ki_panorama_cpu_screen6_background \
	    --redefine-sym=__wrap_ki_projected_screen8_background=ki_panorama_cpu_screen8_background $@
$(OBJECTS): $(addprefix $(N64)/mk/,playable.mk sdk.mk arenas.mk opening.mk warnings.mk profiles/game.mk profiles/diagnostics.mk) \
    $(ROOT)/warnings.mk
include $(N64)/mk/build_config.mk
fighters.o combat.o state.o: $(CARTRIDGE_CINEMATICS_HEADER)
# Make the core tables before compiling; the .d files track later changes.
$(OBJECTS): | $(ARCADE_CORE_HEADERS)
include $(ROOT)/platform/n64/mk/dependencies.mk
