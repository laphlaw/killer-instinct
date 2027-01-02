# Compile-time tables in build/generated, made from the RAM snapshots. Both
# games compile them, so every build that includes arcade.mk can make them.
# Some tools write a movie bank with the table; their inventories go to
# build/asset-reports.
ARCADE_GENERATED_HEADERS := $(addprefix $(ARCADE_SOURCE)/build/generated/,combat_data.h \
    command_data.h cpu_ai_data.h audio_data.h attract_data.h attract_overlay_data.h \
    ending_data.h records_ui_data.h victory_audio_data.h)
ARCADE_REPORTS := $(ARCADE_SOURCE)/build/asset-reports
ARCADE_SELECTION := $(ARCADE_SOURCE)/assets/generated/selection

$(ARCADE_SOURCE)/build/generated/combat_data.h: $(ARCADE_TOOLS)/extract_combat.py $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)"

$(ARCADE_SOURCE)/build/generated/command_data.h: $(ARCADE_TOOLS)/extract_commands.py $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)"

$(ARCADE_SOURCE)/build/generated/cpu_ai_data.h: $(ARCADE_TOOLS)/extract_cpu_ai.py $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)"

$(ARCADE_SOURCE)/build/generated/audio_data.h $(ARCADE_SOURCE)/assets/generated/audio/u10-l1 &: \
    $(ARCADE_TOOLS)/extract_audio.py $(ARCADE_MAIN_RAM)
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)"

$(ARCADE_SELECTION)/victory-movies.bin $(ARCADE_SOURCE)/build/generated/victory_audio_data.h &: \
    $(ARCADE_TOOLS)/build_selection_movies.py $(ARCADE_SELECTION_RAM)
	mkdir -p "$(ARCADE_REPORTS)"
	python3 "$<" --ram "$(ARCADE_SELECTION_RAM)" --disk "$(ARCADE_DISK)" --kind victory --include-eyedol \
	    --output "$(ARCADE_SELECTION)/victory-movies.bin" \
	    --header "$(ARCADE_SOURCE)/build/generated/victory_audio_data.h" \
	    --report "$(ARCADE_REPORTS)/victory-movies-inventory.json"

$(ARCADE_SELECTION)/ending-movies.bin $(ARCADE_SOURCE)/build/generated/ending_data.h &: \
    $(ARCADE_TOOLS)/build_ending_movies.py $(ARCADE_SELECTION_RAM)
	mkdir -p "$(ARCADE_REPORTS)"
	python3 "$<" --ram "$(ARCADE_SELECTION_RAM)" --disk "$(ARCADE_DISK)" \
	    --output "$(ARCADE_SELECTION)/ending-movies.bin" \
	    --header "$(ARCADE_SOURCE)/build/generated/ending_data.h" \
	    --report "$(ARCADE_REPORTS)/ending-movies-inventory.json"

$(ARCADE_SELECTION)/attract-movies.bin $(ARCADE_SOURCE)/build/generated/attract_data.h &: \
    $(ARCADE_TOOLS)/build_attract_movies.py $(ARCADE_SELECTION_RAM)
	mkdir -p "$(ARCADE_REPORTS)"
	python3 "$<" --ram "$(ARCADE_SELECTION_RAM)" --disk "$(ARCADE_DISK)" \
	    --output "$(ARCADE_SELECTION)/attract-movies.bin" \
	    --header "$(ARCADE_SOURCE)/build/generated/attract_data.h" \
	    --report "$(ARCADE_REPORTS)/attract-movies-inventory.json"

# Source initials grid/chords and qualification palette; no artwork replacement.
$(ARCADE_SOURCE)/build/generated/records_ui_data.h: $(ARCADE_TOOLS)/build_records_ui.py \
    $(ARCADE_TOOLS)/inventory_selection.py $(ARCADE_SELECTION_RAM)
	python3 "$<" --ram "$(ARCADE_SELECTION_RAM)" --output "$@"

$(ARCADE_SOURCE)/build/generated/attract_overlay_data.h: $(ARCADE_TOOLS)/build_attract_overlay.py \
    $(ARCADE_SELECTION_RAM)
	python3 "$<" --ram "$(ARCADE_SELECTION_RAM)" --output "$@"

# Optional independent Castle CPU timing profile.
.PHONY: cpu-ai-clock-assets
cpu-ai-clock-assets: $(ARCADE_SOURCE)/build/generated/cpu_ai_clock_data.h
$(ARCADE_SOURCE)/build/generated/cpu_ai_clock_data.h: $(ARCADE_TOOLS)/extract_cpu_ai_clock.py $(ARCADE_TOOLS)/build_selection_movies.py \
    $(ARCADE_TOOLS)/arcade_ram.py $(ARCADE_MAIN_RAM) $(wildcard $(ARCADE_DISK))
	python3 "$<" --ram "$(ARCADE_MAIN_RAM)" --disk "$(ARCADE_DISK)" --output "$@"

# Optional host-only reduction of the cold title's input-independent work.
# Keep this separate from the credit policy and normal gameplay builds.
.PHONY: cpu-ai-title-assets
cpu-ai-title-assets: $(ARCADE_SOURCE)/build/generated/cpu_ai_title_data.h
$(ARCADE_SOURCE)/build/generated/cpu_ai_title_data.h: $(ARCADE_TOOLS)/build_title_clock.c \
    $(ARCADE_SOURCE)/build/generated/cpu_ai_clock_data.h $(ARCADE_SOURCE)/build/generated/audio_data.h \
    $(ARCADE_SOURCE)/runtime/movie.c $(ARCADE_SOURCE)/runtime/movie.h \
    $(wildcard $(ARCADE_SOURCE)/runtime/ai_clock/*.h) $(ARCADE_SELECTION_RAM) $(wildcard $(ARCADE_DISK))
	cc -std=c11 -O2 -ffp-contract=off -I"$(ARCADE_SOURCE)" -I"$(ARCADE_SOURCE)/core" \
	    -DKI_FRAME_EXPORT -DKI_CASTLE_CLOCK "$<" "$(ARCADE_SOURCE)/runtime/movie.c" -lm -o "$@.host"
	"$@.host" "$(ARCADE_SELECTION_RAM)" "$(ARCADE_DISK)" > "$@.tmp" && mv "$@.tmp" "$@"
