# N64 must never import the desktop source list.
ifeq ($(filter $(DESKTOP_PLATFORM),macos linux windows),)
$(error platform/desktop/game/sources.mk requires DESKTOP_PLATFORM=macos, linux or windows)
endif
# Game code for macOS, Linux and Windows. runtime/ also builds for N64.
DESKTOP_GAME_DIRS := $(ROOT)/runtime $(ROOT)/platform/desktop/game $(ROOT)/platform/desktop/ki2
# The generated audio_data.h names core headers from core/. The vendored
# decoder's headers are searched as system headers, so the game's warnings do
# not apply to them.
DESKTOP_AUDIO_INCLUDES := -I$(ROOT)/core -isystem $(ROOT)/third_party/dcs
# Includes name files from the repository root. The game folder selects ki_platform.h.
DESKTOP_INCLUDES := -I$(ROOT) -I$(ROOT)/platform/desktop/game
vpath %.c $(DESKTOP_GAME_DIRS)
vpath %.cpp $(DESKTOP_GAME_DIRS)
DESKTOP_C := app_trace attract cabinet_ui combo_challenges combo_labels ending endurance fall_scene io ki2_castle_effects ki2_museum_effects ki2_spaceship_effects ki2_screen_flash ki2_screen_weather ki2_layered_stage ki2_projected_objects ki2_projected_scene ki2_projected_scene_codec ki2_projected_stage ki2_scenery_contact ki2_scenery_debris ki2_scenery_particles ki2_scenery_props ki2_scenery_weather ki2_stage layered_motion layered_stage movie arcade_ai practice projected_draw projected_stage records records_ui selection selection_art session stage
DESKTOP_CXX := audio music_track
