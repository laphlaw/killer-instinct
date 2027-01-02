# Shared desktop resource packaging and generated build inputs.
ifndef ROOT
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
endif
DESKTOP_PLATFORM ?= desktop-assets
DESKTOP_ASSETS_DIR := $(ROOT)/build/desktop
DESKTOP_RESOURCES ?= $(DESKTOP_ASSETS_DIR)/Resources
include $(ROOT)/platform/desktop/game/content.mk
PORTRAIT_BUILD_BANKS := 1
include $(ROOT)/tools/assets/arcade.mk

CACHED_STAGES := glacius castle gym temple statue factory lava catwalk ruins skull street
STAGE_CACHES := $(addprefix $(ROOT)/assets/generated/,$(addsuffix /cache.bin,$(CACHED_STAGES)))
LAYERED_CACHES := $(ROOT)/assets/generated/reactor/cache.bin $(ROOT)/assets/generated/canyon/cache.bin

# The Enhanced narration with "2025" for "1995", made from the sound ROMs and
# the year clip. The N64 bundle packs it too. Without it, both play the
# original cue.
ULTRA64_2025 := $(ROOT)/assets/generated/audio/ultra64-2025.wav
ULTRA64_YEAR_CLIP := $(ROOT)/content/audio/ultra64/year-2025.mp3
# The Enhanced combo labels, drawn from the original combo font.
ENHANCED_LABELS := $(addprefix $(ROOT)/content/packs/graphics/ki-enhanced/,crazy.bin godlike.bin)
HUD_REPORT := $(ROOT)/build/verification/hud-assets.json
# The high-resolution menu font, drawn by platform/desktop/shared/ui_canvas.c.
MENU_FONT := $(ROOT)/third_party/fonts/barlow/BarlowSemiCondensed-SemiBold.ttf

.PHONY: desktop-assets
desktop-assets: $(addprefix $(ROOT)/build/generated/,combat_data.h command_data.h cpu_ai_data.h records_ui_data.h attract_overlay_data.h)
desktop-assets: $(ROOT)/assets/generated/hud.bin $(ENHANCED_LABELS) | $(DESKTOP_ASSETS_DIR)
SELECTION_ASSETS := $(addprefix $(ROOT)/assets/generated/selection/,cabinet-prompts.bin records-attract.bin cabinet-title.bin selection-art.bin selection-ui.bin selection-movies.bin victory-movies.bin attract-movies.bin ending-movies.bin)
PROJECTED_STAGES := stage6 stage7 stage8 stage9
PROJECTED_CACHES := $(foreach stage,$(PROJECTED_STAGES),$(addprefix $(ROOT)/assets/generated/$(stage)/,cache.bin fall.bin))
desktop-assets: $(KI2_CATALOG) $(SELECTION_ASSETS) $(PROJECTED_CACHES) $(STAGE_CACHES) $(LAYERED_CACHES)
desktop-assets: $(addprefix $(ROOT)/build/generated/,audio_data.h attract_data.h ending_data.h victory_audio_data.h)
desktop-assets: $(ARCADE_CORE_HEADERS) $(MENU_FONT) $(PORTRAIT_TIMING)
desktop-assets: $(addprefix $(ROOT)/assets/generated/,audio/u10-l1 combo.bin hit-effects.bin stage7/palette.bin)
	@set -eu; \
	staged=$$(mktemp -d "$(DESKTOP_ASSETS_DIR)/resources.XXXXXX"); \
	trap 'rm -rf "$$staged"' 0; \
	chmod 755 "$$staged"; \
	mkdir -p "$$staged/assets"; \
	cp $(SELECTION_ASSETS) "$$staged/assets/"; \
	python3 "$(ROOT)/tools/build/package_stage_pack.py" --output "$$staged/assets"; \
	cp $(FIGHTER_ASSETS) $(addprefix $(ROOT)/assets/generated/,hud.bin combo.bin hit-effects.bin) "$$staged/assets/"; \
	for stage in $(CACHED_STAGES); do mkdir -p "$$staged/assets/$$stage"; cp "$(ROOT)/assets/generated/$$stage/cache.bin" "$$staged/assets/$$stage/"; done; \
	for stage in reactor canyon $(PROJECTED_STAGES); do mkdir -p "$$staged/assets/$$stage"; cp "$(ROOT)/assets/generated/$$stage/cache.bin" "$$staged/assets/$$stage/"; done; \
	for stage in $(PROJECTED_STAGES); do cp "$(ROOT)/assets/generated/$$stage/fall.bin" "$$staged/assets/$$stage/"; done; \
	cp "$(ROOT)/assets/generated/stage7/palette.bin" "$$staged/assets/stage7/palette.bin"; \
	mkdir -p "$$staged/assets/audio"; \
	cp "$(ROOT)/assets/generated/audio/"*-l1 "$$staged/assets/audio/"; \
	if [ -f "$(ULTRA64_2025)" ]; then cp "$(ULTRA64_2025)" "$$staged/assets/audio/"; fi; \
	cp "$(ROOT)/third_party/dcs/LICENSE.txt" "$$staged/DCS-LICENSE.txt"; \
	mkdir -p "$$staged/assets/fonts"; \
	cp $(MENU_FONT) "$$staged/assets/fonts/"; \
	cp "$(ROOT)/third_party/fonts/barlow/OFL.txt" "$$staged/FONT-LICENSE.txt"; \
	mkdir -p "$$staged/presentation/presets"; \
	cp "$(ROOT)/content/presets/"*.json "$$staged/presentation/presets/"; \
	python3 "$(ROOT)/tools/build/package_presentation.py" --output "$$staged/presentation"; \
	mkdir -p "$(DESKTOP_RESOURCES)"; \
	rsync -a --delete-after --delay-updates "$$staged/" "$(DESKTOP_RESOURCES)/"

$(DESKTOP_ASSETS_DIR):
	mkdir -p "$@"

# Needs FFmpeg and NumPy; tools/assets/setup.py runs it.
.PHONY: ultra64-2025
ultra64-2025: $(ULTRA64_2025)
$(ULTRA64_2025): $(ROOT)/tools/assets/make_ultra64_2025.py $(ROOT)/tools/assets/render_dcs_cue.cpp \
    $(ROOT)/content/audio/ultra64/provenance.json $(ULTRA64_YEAR_CLIP) $(ROOT)/assets/generated/audio/u10-l1
	python3 $< --rom-dir "$(ROOT)/assets/generated/audio" --output "$@"

# The fighter banks and the core tables come from tools/assets/core_tables.mk.
FIGHTER_ASSETS := $(addprefix $(ROOT)/build/fighter-stream-evidence/,fighter-stream.bin fighter-effects.bin)
desktop-assets: $(FIGHTER_ASSETS)

# The compile-time tables come from tools/assets/generated_tables.mk.

# Same verified cache format; source identity/format assertions stay in the converter.
$(STAGE_CACHES): $(ROOT)/tools/assets/build_flat_stage_cache.py $(ROOT)/tools/assets/build_stage_cache.py
	python3 $(ROOT)/tools/assets/build_flat_stage_cache.py --stage $(notdir $(@D)) --verify "$(ARCADE_DISK)" "$(ROOT)/build/generated/$(notdir $(@D))-v1.bin"
	python3 $(ROOT)/tools/assets/build_stage_cache.py "$(ROOT)/build/generated/$(notdir $(@D))-v1.bin" "$@"

# Original bundles and source boot values; native data container, no emulation.
$(LAYERED_CACHES) &: $(ROOT)/tools/assets/build_layered_stage_cache.py $(ROOT)/tools/assets/decode_layered_stages.py $(ARCADE_MAIN_RAM) $(ARCADE_CANYON_RAM) $(ARCADE_REACTOR_RAM) | $(DESKTOP_ASSETS_DIR)
	cache_work=$$(mktemp -d "$(DESKTOP_ASSETS_DIR)/layered-assets.XXXXXX"); python3 "$(ROOT)/tools/assets/build_layered_stage_cache.py" --ram "$(ARCADE_MAIN_RAM)" --canyon $(ARCADE_CANYON_RAM) --reactor $(ARCADE_REACTOR_RAM) --output "$$cache_work/data" && mkdir -p "$(ROOT)/assets/generated/reactor" "$(ROOT)/assets/generated/canyon" && cp "$$cache_work/data/reactor.bin" "$(ROOT)/assets/generated/reactor/cache.bin" && cp "$$cache_work/data/canyon.bin" "$(ROOT)/assets/generated/canyon/cache.bin"

$(ROOT)/assets/generated/stage9/cache.bin $(ROOT)/assets/generated/stage9/fall.bin &: $(ROOT)/tools/assets/build_projected_stage_cache.py $(ARCADE_MAIN_RAM) $(ARCADE_STAGE9_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)" --disk "$(ARCADE_DISK)" --fall-ram "$(ARCADE_STAGE9_RAM)" --output "$(ROOT)/assets/generated/stage9/cache.bin"

$(ROOT)/assets/generated/stage8/cache.bin $(ROOT)/assets/generated/stage8/fall.bin &: $(ROOT)/tools/assets/build_projected_stage_cache.py $(ARCADE_MAIN_RAM) $(ARCADE_STAGE8_RAM)
	python3 "$<" --stage 8 --ram "$(ARCADE_MAIN_RAM)" --disk "$(ARCADE_DISK)" --fall-ram "$(ARCADE_STAGE8_RAM)" --output "$(ROOT)/assets/generated/stage8/cache.bin"

$(ROOT)/assets/generated/stage6/cache.bin $(ROOT)/assets/generated/stage6/fall.bin &: $(ROOT)/tools/assets/build_projected_stage_cache.py $(ARCADE_MAIN_RAM) $(ARCADE_STAGE6_RAM)
	python3 "$<" --stage 6 --ram "$(ARCADE_MAIN_RAM)" --disk "$(ARCADE_DISK)" --fall-ram "$(ARCADE_STAGE6_RAM)" --output "$(ROOT)/assets/generated/stage6/cache.bin"

# Original selection data; generation completes before any app consumes it.
$(ROOT)/assets/generated/selection/selection-movies.bin: $(ROOT)/tools/assets/build_selection_movies.py $(ARCADE_SELECTION_RAM) | $(DESKTOP_ASSETS_DIR)
	python3 "$<" --ram "$(ARCADE_SELECTION_RAM)" --disk "$(ARCADE_DISK)" --output "$@" --report "$(DESKTOP_ASSETS_DIR)/selection-movies-inventory.json"

$(ROOT)/assets/generated/selection/selection-art.bin $(ROOT)/assets/generated/selection/selection-ui.bin &: $(ROOT)/tools/assets/inventory_selection.py $(ROOT)/tools/assets/decode_fighters.py $(ROOT)/tools/assets/build_fighter_stream.py $(ARCADE_SELECTION_RAM) | $(DESKTOP_ASSETS_DIR)
	selection_work=$$(mktemp -d "$(DESKTOP_ASSETS_DIR)/selection-assets.XXXXXX"); python3 "$(ROOT)/tools/assets/inventory_selection.py" --ram "$(ARCADE_SELECTION_RAM)" --ui --output "$$selection_work/data" && mkdir -p "$(ROOT)/assets/generated/selection" && cp "$$selection_work/data/selection-art.bin" "$$selection_work/data/selection-ui.bin" "$(ROOT)/assets/generated/selection/"

$(ROOT)/assets/generated/selection/cabinet-title.bin: $(ROOT)/tools/assets/build_cabinet_title.py $(ROOT)/tools/assets/inventory_selection.py $(ARCADE_SELECTION_RAM) | $(DESKTOP_ASSETS_DIR)
	python3 "$<" --ram "$(ARCADE_SELECTION_RAM)" --output "$@" --report "$(DESKTOP_ASSETS_DIR)/cabinet-title.json"

$(ROOT)/assets/generated/selection/cabinet-prompts.bin: $(ROOT)/tools/assets/build_cabinet_prompts.py $(ARCADE_MAIN_RAM) | $(DESKTOP_ASSETS_DIR)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)" --output "$@" --report "$(DESKTOP_ASSETS_DIR)/cabinet-prompts.json"
$(ROOT)/assets/generated/selection/records-attract.bin: $(ROOT)/tools/assets/build_records_attract.py $(ARCADE_SELECTION_RAM) | $(DESKTOP_ASSETS_DIR)
	python3 "$<" --ram "$(ARCADE_SELECTION_RAM)" --output "$@" --report "$(DESKTOP_ASSETS_DIR)/records-attract-inventory.json"

# extract_hud.py writes the report with combo.bin; make it again if it is gone.
$(ENHANCED_LABELS) &: $(ROOT)/tools/assets/build_enhanced_combo_labels.py $(ROOT)/assets/generated/combo.bin
	test -f "$(HUD_REPORT)" || python3 "$(ROOT)/tools/assets/extract_hud.py" --ram "$(ARCADE_MAIN_RAM)"
	python3 "$<" --bank "$(ROOT)/assets/generated/combo.bin" --metadata "$(HUD_REPORT)" \
	    --output "$(ROOT)/content/packs/graphics/ki-enhanced"
