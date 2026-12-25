# Stage pack inputs and catalog for desktop builds. Never part of N64 assets.
ifeq ($(filter $(DESKTOP_PLATFORM),macos linux windows desktop-assets),)
$(error platform/desktop/game/content.mk requires DESKTOP_PLATFORM=macos, linux, windows or desktop-assets)
endif
KI2_STAGES := stage00 stage01 stage03 stage04 stage05 stage11 stage12 stage15 stage06 stage07 stage08 stage09 stage10
KI2_PACK_ROOT := $(ROOT)/content/packs/stages/ki2
KI2_CACHES := $(addprefix $(KI2_PACK_ROOT)/assets/,$(addsuffix /cache.bin,$(KI2_STAGES))) $(KI2_PACK_ROOT)/assets/stage05/bridge.bin $(KI2_PACK_ROOT)/assets/projected-constants.bin $(KI2_PACK_ROOT)/assets/scenery-particles.bin $(KI2_PACK_ROOT)/assets/scenery-props.bin $(KI2_PACK_ROOT)/assets/scenery-weather-v2.bin $(KI2_PACK_ROOT)/assets/scenery-debris.bin $(KI2_PACK_ROOT)/assets/stage-audio.bin
KI2_CATALOG := $(ROOT)/build/generated/ki2_stage_pack.h

# The pack is made from Killer Instinct 2 files. Without any of them the game
# leaves out the KI2 stages; with some missing the packager fails.
KI2_INSTALLED := $(wildcard $(KI2_CACHES))

# Stage catalog/payloads belong to a content pack, not a platform adapter.
$(KI2_CATALOG): $(KI2_PACK_ROOT)/pack.json $(if $(KI2_INSTALLED),$(KI2_CACHES)) $(ROOT)/tools/presentation/stages.py $(ROOT)/tools/presentation/content.py $(ROOT)/tools/build/package_stage_pack.py
	python3 "$(ROOT)/tools/build/package_stage_pack.py" --catalog "$@"
