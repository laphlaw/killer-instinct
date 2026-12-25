# Opt-in diagnostics for the game build. Use a separate N64_GAME_OUT:
#   gmake n64 N64_AUDIO_HANDOFF_TRACE=1 N64_GAME_OUT="$PWD/build/n64-trace"

# Record audio device timing across the versus and fight handoffs.
ifeq ($(N64_AUDIO_HANDOFF_TRACE),1)
N64_CFLAGS += -DKI_N64_AUDIO_HANDOFF_TRACE=1
N64_CXXFLAGS += -DKI_N64_AUDIO_HANDOFF_TRACE=1
DIAGNOSTIC_OBJECTS += audio_handoff_trace.o
endif

# Send log text over SummerCart USB. Text sends can wait for a host.
ifeq ($(N64_CART_USB_TRACE),1)
N64_CFLAGS += -DKI_N64_CART_USB_TRACE=1
endif

# Arm the packed finisher replays when an emulator log is attached.
ifneq ($(strip $(N64_FINISHER_REPLAYS)),)
N64_CFLAGS += -DKI_N64_FINISHER_REPLAYS=1
endif

# Log the cost of each stage renderer step, or of each optional effect.
ifeq ($(N64_STAGE_PROFILE),1)
N64_CFLAGS += -DKI_N64_STAGE_PROFILE=1
DIAGNOSTIC_OBJECTS += stage_profile.o
endif
ifeq ($(N64_EFFECT_PROFILE),1)
N64_CFLAGS += -DKI_N64_EFFECT_PROFILE=1
DIAGNOSTIC_OBJECTS += effect_profile.o
endif

# Show every startup step on screen and stop on the first audio failure. This
# brings the display up first and decodes audio after the arena bank.
BOOT_POLICY := $(N64)/src/runtime/boot
ifeq ($(N64_BOOT_DIAGNOSTICS),1)
BOOT_POLICY := $(N64)/src/diagnostics/boot
N64_CFLAGS += -DKI_N64_BOOT_DIAGNOSTICS=1
N64_CXXFLAGS += -DKI_N64_BOOT_DIAGNOSTICS=1
endif
main.o: LOCAL_FLAGS += -iquote $(BOOT_POLICY)

# Log the recovered CPU's decisions.
ifeq ($(N64_AI_TRACE),1)
N64_CFLAGS += -DKI_N64_AI_TRACE=1
endif
