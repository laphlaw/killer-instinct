# The normal game. Every definition the game build passes to a compiler or
# assembler is set here; a 1 or 0 selects a path and GAME_*TUNABLES set sizes
# or periods. Optional diagnostics are in diagnostics.mk.

# All C objects. Shared core and runtime code tests these.
GAME_C_FEATURES := KI_EFFECT_OPTIONS=1 KI_FEEDBACK_REGION=1 KI_RECORDS_BACKDROP_EXTERNAL=1
GAME_C_TUNABLES := KI_N64_TELEMETRY_PERIOD=60 KI_N64_EXTRA_EFFECTS_DEFAULT=1

records_store.o records_compact.o records_split.o: OBJECT_OPT := -Os

# All C++ objects.
GAME_CXX_FEATURES := KI_DCS_VADPCM=1 KI_DCS_HUFF_CONSUME=1 KI_DCS_FFT_TRIVIAL=1 \
    KI_DCS_RSP_IFFT=1
GAME_CXX_TUNABLES := KI_AUDIO_ROM_CACHE_SLOTS=64

# Fast triangle submission uses the packet layout of this libdragon build.
SDK_HASH := $(word 1,$(shell shasum -a 256 $(N64_LIBDIR)/libdragon.a))
# Original archive and its deterministic mips64-elf-objcopy -D -g equivalent.
STORM_TRIANGLE_SDKS := 9ffe851be4e7873289459de150db35ede992af92e32a71a43752612384bcfa29 \
    35de90cb1a89ee20cc2c3ced523f005fd5aef436cfe9fc3b18ccd0a687982ddf
STORM_TRIANGLE_ABI := $(if $(filter $(STORM_TRIANGLE_SDKS),$(SDK_HASH)),1,0)

# Objects that depend on a local code path.
KI_LRINTF := lrintf=ki_n64_lrintf
math_compat.o: OBJECT_DEFINES := KI_N64_ROUND_HW=1
layered_panorama.o: OBJECT_DEFINES := ki_n64_layered_panorama=__wrap_ki_layered_panorama
fighters.o: OBJECT_DEFINES := $(KI_LRINTF) KI_FIGHTER_EFFECT_CACHE_SLOTS=1
animation.o character_sound.o character_sound_call.o character_sound_data.o commands.o \
    effect_config.o palette_commands.o: OBJECT_DEFINES := $(KI_LRINTF)
cpu_ai.o cpu_ai_controls.o cpu_ai_crouch_pose.o cpu_ai_damage.o cpu_ai_difficulty.o \
    cpu_ai_engine.o cpu_ai_entry.o cpu_ai_initial.o cpu_ai_interrupt.o cpu_ai_lifecycle.o \
    cpu_ai_native.o cpu_ai_objects.o cpu_ai_policy.o cpu_ai_selector.o cpu_ai_timed.o \
    cpu_ai_vm.o: OBJECT_DEFINES := $(KI_LRINTF)
game.o: OBJECT_DEFINES := $(KI_LRINTF)
simulation.o: OBJECT_DEFINES := $(KI_LRINTF)
menu_movie.o: OBJECT_DEFINES := KI_MOVIE_FAST_IDCT=1
projected_rdp.o: OBJECT_DEFINES := KI_N64_STORM_TRIANGLE_ABI=$(STORM_TRIANGLE_ABI)
usb.o: OBJECT_DEFINES := KI_LIBDRAGON_USB_SOURCE=\"$(LIBDRAGON_SRC)/src/usb.c\"
audio_device.o: OBJECT_DEFINES := KI_LIBDRAGON_AUDIO_SOURCE=\"$(LIBDRAGON_SRC)/src/audio.c\" __LIBDRAGON_INTERNAL_BUILD
rsp_stage_decode.o: RSPASFLAGS += -DKI_RSP_CREDITS=1

# Optimize the resident code for size where the audio and body banks need RDRAM.
cart64_movies.o arcade_opening.o main.o frontend.o combat.o cpu_ai_data.o \
    cpu_ai.o cpu_ai_controls.o cpu_ai_crouch_pose.o cpu_ai_damage.o cpu_ai_difficulty.o \
    cpu_ai_engine.o cpu_ai_entry.o cpu_ai_initial.o cpu_ai_interrupt.o cpu_ai_lifecycle.o \
    cpu_ai_native.o cpu_ai_objects.o cpu_ai_policy.o cpu_ai_selector.o cpu_ai_timed.o cpu_ai_vm.o \
    player_menu.o practice.o menu_selection.o menu_records_ui.o menu_cabinet_ui.o state.o \
    menu_session.o menu_attract.o menu_ending.o ultra64_voice.o cold_assets.o assets.o \
    cart64_stage.o usb.o sc64_reload.o records_frontend.o menu_records.o: OBJECT_OPT := -Os

# Options that do not select a code path.
arena_renderer.o: LOCAL_FLAGS += -I$(CURDIR)
# These compile code from elsewhere, which keeps the SDK's warnings.
DCSDecoder.o DCSDecoderNative.o: KI_N64_CXX_WARNINGS :=
DCSDecoder.o DCSDecoderNative.o: LOCAL_FLAGS += -Wno-error=sign-compare -Wno-error=misleading-indentation
movie_zstd.o usb.o audio_device.o: KI_N64_C_WARNINGS :=

N64_CFLAGS += $(addprefix -D,$(GAME_C_FEATURES) $(GAME_C_TUNABLES))
N64_CXXFLAGS += $(addprefix -D,$(GAME_CXX_FEATURES) $(GAME_CXX_TUNABLES))
