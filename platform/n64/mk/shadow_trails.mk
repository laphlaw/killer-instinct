# Run the calibration fights on the build host. The generated pose decisions and
# the local game assets used to produce them stay in the build directory.
SHADOW_HOST_CC ?= cc
SHADOW_TOOLS := $(N64)/tools/shadow_trails
SHADOW_OUT := .shadow-profile
SHADOW_SOURCES := $(SHADOW_TOOLS)/profile.c $(addprefix $(ROOT)/core/,game/game.c game/state.c \
    combat/combat.c combat/commands.c simulation/simulation.c simulation/animation.c \
    effects/effects.c render/palette_commands.c audio/character_sound.c \
    audio/character_sound_data.c audio/character_sound_call.c) $(ROOT)/runtime/projected_stage.c
SHADOW_OBJECTS := $(addprefix $(SHADOW_OUT)/,$(notdir $(SHADOW_SOURCES:.c=.o)))
SHADOW_BANKS := $(ROOT)/build/fighter-stream-evidence/fighter-stream.bin \
    $(ROOT)/assets/generated/hit-effects.bin $(ROOT)/assets/generated/stage7/cache.bin

$(SHADOW_OUT):
	@mkdir -p "$@"

define shadow_host_object
$(SHADOW_OUT)/$(notdir $(1:.c=.o)): $(1) | $(SHADOW_OUT) $(ARCADE_CORE_HEADERS)
	$$(SHADOW_HOST_CC) -I"$$(ROOT)" -O2 -std=gnu11 -ffp-contract=off -frounding-math -MMD -MP -c "$$<" -o "$$@"
endef
$(foreach source,$(SHADOW_SOURCES),$(eval $(call shadow_host_object,$(source))))
-include $(SHADOW_OBJECTS:.o=.d)

$(SHADOW_OUT)/profile.o: $(ROOT)/core/generated/fighter_stream_data.h
$(SHADOW_OUT)/combat.o: $(ROOT)/build/generated/combat_data.h
$(SHADOW_OUT)/commands.o: $(ROOT)/build/generated/command_data.h
$(SHADOW_OUT)/profile: $(SHADOW_OBJECTS)
	$(SHADOW_HOST_CC) $^ -lm -o "$@"

$(SHADOW_OUT)/shadow_trail_profile.h: $(SHADOW_TOOLS)/build_profile.py $(SHADOW_OUT)/profile $(SHADOW_BANKS)
	python3 "$<" "$@.tmp" $(SHADOW_OUT)/profile $(SHADOW_BANKS)
	mv "$@.tmp" "$@"

shadow_trails.o: LOCAL_FLAGS += -iquote $(SHADOW_OUT)
shadow_trails.o: $(N64)/src/render/effects/shadow_trails.c $(SHADOW_OUT)/shadow_trail_profile.h
