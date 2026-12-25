# Tables the shared core compiles in, made from the main RAM snapshot.
# arcade.mk includes this file, so every build that reads the snapshots can
# make them. Git ignores the tables; see ARCADE_CORE_HEADERS in arcade.mk.
ARCADE_TOOLS := $(ARCADE_SOURCE)/tools/assets
ARCADE_CORE := $(ARCADE_SOURCE)/core/generated

# The sprite types core/effects/shadow_draw.h reads; fighters.bin is a by-product.
$(ARCADE_CORE)/fighter_data.h $(ARCADE_SOURCE)/assets/generated/fighters.bin &: \
    $(ARCADE_TOOLS)/decode_fighters.py $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)" --out "$(ARCADE_SOURCE)/build/fighters"

# The fighter banks and their tables. The N64 component ROMs use the compact
# cinematics table in place of the native one.
ARCADE_FIGHTER_BANKS := $(addprefix $(ARCADE_SOURCE)/build/fighter-stream-evidence/,fighter-stream.bin \
    fighter-effects.bin groups.json)
$(ARCADE_FIGHTER_BANKS) $(ARCADE_CORE)/fighter_stream_data.h $(ARCADE_CORE)/fighter_stream_native_cinematics.h \
    $(ARCADE_COMPACT_CINEMATICS) &: $(addprefix $(ARCADE_TOOLS)/,build_fighter_stream.py decode_fighters.py \
    inventory_character.py) $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)" --disk "$(ARCADE_DISK)" \
	    --manifest "$(ARCADE_SOURCE)/build/fighter-stream-evidence/manifest.json"

# The native bank also supplies source Canyon geometry data to the owned core.
$(ARCADE_SOURCE)/assets/generated/hit-effects.bin $(ARCADE_CORE)/hit_effects_data.h &: \
    $(ARCADE_TOOLS)/build_hit_effects.py $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)"

$(ARCADE_SOURCE)/assets/generated/hud.bin $(ARCADE_SOURCE)/assets/generated/combo.bin $(ARCADE_CORE)/hud_data.h &: \
    $(ARCADE_TOOLS)/extract_hud.py $(ARCADE_TOOLS)/decode_fighters.py $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)"

# Both the desktop stage and the N64 shadow replay use this stage bundle.
$(ARCADE_SOURCE)/assets/generated/stage7/cache.bin $(ARCADE_SOURCE)/assets/generated/stage7/fall.bin $(ARCADE_SOURCE)/assets/generated/stage7/palette.bin &: $(ARCADE_SOURCE)/tools/assets/build_projected_stage_cache.py $(ARCADE_MAIN_RAM) $(ARCADE_STAGE7_RAM)
	python3 "$<" --stage 7 --ram "$(ARCADE_MAIN_RAM)" --disk "$(ARCADE_DISK)" --fall-ram "$(ARCADE_STAGE7_RAM)" --output "$(ARCADE_SOURCE)/assets/generated/stage7/cache.bin"
