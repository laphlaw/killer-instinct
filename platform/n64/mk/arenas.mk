# Preserve object basenames and link order across playable and diagnostic profiles.
N64_SUBSYSTEMS := arenas arenas/canyon arenas/flat arenas/layered arenas/coliseum \
    arenas/projected arenas/chicago_rooftop arenas/castle_rooftop arenas/desert_rooftop arenas/sky_platform \
    diagnostics/profiling render/controls render/display render/effects render/fighters \
    render/hud render/sprites
N64_SOURCE_DIRS := $(addprefix $(ROOT)/platform/n64/src/,$(N64_SUBSYSTEMS))
N64_CFLAGS += $(addprefix -I,$(N64_SOURCE_DIRS))
N64_CXXFLAGS += $(addprefix -I,$(N64_SOURCE_DIRS))
RSPASFLAGS += $(addprefix -I,$(N64_SOURCE_DIRS))
vpath %.c $(N64_SOURCE_DIRS)
vpath %.S $(N64_SOURCE_DIRS) $(ROOT)/platform/n64
