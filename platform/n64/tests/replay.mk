# Both replay binaries run the simulation without a display or asset device.
REPLAY_SOURCES := $(filter-out %/fighters.c %/hud.c %/hit_effects.c,$(CORE_SOURCES))
REPLAY_OBJECTS := $(addprefix $(BUILD_DIR)/,$(notdir $(REPLAY_SOURCES:.c=.o))) $(BUILD_DIR)/math_compat.o

.PHONY: list-replay-sources
list-replay-sources:
	@echo $(REPLAY_SOURCES)
