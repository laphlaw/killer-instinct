# Mac UI/device adapter for the shared desktop game. No N64 SDK tools.
.DEFAULT_GOAL := all
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
OUT := $(ROOT)/build/macos
ifeq ($(KI_CASTLE_CLOCK),1)
OUT := $(ROOT)/build/macos-castle-clock
CLOCK_FLAGS := -DKI_CASTLE_CLOCK
else
CLOCK_FLAGS := -DKI_CABINET_CLOCK
endif
$(OUT)/movie.o $(OUT)/runtime.o: CFLAGS += $(CLOCK_FLAGS) -I$(ROOT)/core
$(OUT)/runtime.o: $(addprefix $(ROOT)/build/generated/,cpu_ai_clock_data.h cpu_ai_title_data.h audio_data.h)
APP := $(OUT)/Killer-Instinct.app
include $(ROOT)/version.mk
RELEASE_APP := $(OUT)/Killer-Instinct-v$(KI_VERSION).app
DESKTOP_PLATFORM := macos
include $(ROOT)/platform/desktop/game/sources.mk
include $(ROOT)/core/sources.mk
ifeq ($(origin DESKTOP_RESOURCES),undefined)
include $(ROOT)/platform/desktop/shared/assets.mk
assets: desktop-assets
else
include $(ROOT)/tools/assets/portrait_timing.mk
endif
CC := xcrun clang
include $(ROOT)/warnings.mk
# Deliberate presentation correction: reject original cross-scanline sprite and
# shadow stores. Standalone source-oracle harnesses retain the original default.
CFLAGS := -std=gnu11 -O2 -g -ffp-contract=off -DKI_PRESENTATION_ROW_CLIP=1 $(KI_C_WARNINGS) $(DESKTOP_INCLUDES)
SHARED := $(CORE_NAMES)
OBJECTS := $(addprefix $(OUT)/,$(addsuffix .o,$(SHARED) $(DESKTOP_C) timing title_break controls ui_canvas posix_system runtime window records_store presentation_settings menu crash_diagnostics))
all: $(APP)/Contents/MacOS/killer-instinct assets
	@printf '%s\n' "$(APP)"
ifeq ($(DESKTOP_RELEASE),1)
all: release-app
endif

.PHONY: release-app
release-app: $(APP)/Contents/MacOS/killer-instinct assets
	@set -eu; \
	staged=$$(mktemp -d "$(OUT)/.release.XXXXXXXX"); \
	trap 'rm -rf "$$staged"' 0; \
	cp -cR "$(APP)" "$$staged/game.app"; \
	rm -rf "$(RELEASE_APP)"; \
	mv "$$staged/game.app" "$(RELEASE_APP)"; \
	printf '%s\n' "$(RELEASE_APP)"
$(OUT):
	mkdir -p "$@"
$(addprefix $(OUT)/,$(addsuffix .o,$(SHARED))): $(OUT)/%.o: %.c | $(OUT)
	$(CC) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OUT)/audio.o: $(ROOT)/platform/desktop/game/audio.cpp $(ROOT)/build/generated/audio_data.h | $(OUT)
	$(CC) -std=c++17 -O2 -g -ffp-contract=off $(KI_CXX_WARNINGS) $(DESKTOP_INCLUDES) $(DESKTOP_AUDIO_INCLUDES) -MMD -MP -c "$<" -o "$@"
$(OUT)/audio_device.o: $(ROOT)/platform/desktop/macos/audio_device.cpp | $(OUT)
	$(CC) -std=c++17 -O2 -g $(KI_CXX_WARNINGS) $(DESKTOP_INCLUDES) -MMD -MP -c "$<" -o "$@"
$(OUT)/music_track.o: $(ROOT)/platform/desktop/game/music_track.cpp | $(OUT)
	$(CC) -std=c++17 -O2 -g $(KI_CXX_WARNINGS) $(DESKTOP_INCLUDES) -MMD -MP -c "$<" -o "$@"
$(OUT)/DCSDecoder.o $(OUT)/DCSDecoderNative.o: $(OUT)/%.o: $(ROOT)/third_party/dcs/%.cpp | $(OUT)
	$(CC) -std=c++17 -O2 -ffp-contract=off -MMD -MP -c "$<" -o "$@"
$(OUT)/arcade_ai.o: CFLAGS += -I$(ROOT)/core
$(OUT)/arcade_ai.o: $(ROOT)/build/generated/audio_data.h
$(addprefix $(OUT)/,$(addsuffix .o,$(DESKTOP_C))): $(OUT)/%.o: %.c | $(OUT)
	$(CC) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OUT)/posix_system.o $(OUT)/title_break.o $(OUT)/controls.o $(OUT)/ui_canvas.o: $(OUT)/%.o: $(ROOT)/platform/desktop/shared/%.c | $(OUT)
	$(CC) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OUT)/timing.o: $(OUT)/%.o: $(ROOT)/platform/desktop/macos/%.c | $(OUT)
	$(CC) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OUT)/runtime.o $(OUT)/app_options.o $(OUT)/menu.o: $(OUT)/%.o: $(ROOT)/platform/desktop/shared/%.m | $(OUT)
	$(CC) $(CFLAGS) -fobjc-arc -MMD -MP -c "$<" -o "$@"
$(OUT)/main.o $(OUT)/window.o $(OUT)/records_store.o $(OUT)/presentation_settings.o $(OUT)/crash_diagnostics.o: $(OUT)/%.o: $(ROOT)/platform/desktop/macos/%.m | $(OUT)
	$(CC) $(CFLAGS) -fobjc-arc -MMD -MP -c "$<" -o "$@"
$(APP)/Contents/MacOS/killer-instinct: $(OBJECTS) $(OUT)/main.o $(OUT)/app_options.o $(addprefix $(OUT)/,$(addsuffix .o,$(DESKTOP_CXX))) $(OUT)/audio_device.o $(OUT)/DCSDecoder.o $(OUT)/DCSDecoderNative.o
	mkdir -p "$(APP)/Contents/MacOS"
	$(CC) $^ -framework Carbon -framework Cocoa -framework GameController -framework AudioToolbox -framework QuartzCore -lc++ -o "$@"
assets: $(APP)/Contents/MacOS/killer-instinct
	@test -d "$(DESKTOP_RESOURCES)/assets" && test -d "$(DESKTOP_RESOURCES)/presentation" && test -f "$(DESKTOP_RESOURCES)/DCS-LICENSE.txt" && test -f "$(DESKTOP_RESOURCES)/assets/fonts/BarlowSemiCondensed-SemiBold.ttf" && test -f "$(DESKTOP_RESOURCES)/FONT-LICENSE.txt" || { echo 'Set DESKTOP_RESOURCES to a prepared Resources directory'; exit 1; }
	mkdir -p "$(APP)/Contents/Resources"
	rsync -a --delete-after --delay-updates "$(DESKTOP_RESOURCES)/" "$(APP)/Contents/Resources/"
	@set -eu; \
	plist="$(APP)/Contents/Info.plist"; \
	previous=$$(plutil -extract CFBundleExecutable raw -o - "$$plist" 2>/dev/null || true); \
	cp "$(ROOT)/platform/desktop/macos/Info.plist" "$$plist"; \
	plutil -replace CFBundleShortVersionString -string "$(KI_VERSION)" "$$plist"; \
	plutil -replace CFBundleVersion -string "$(KI_VERSION)" "$$plist"; \
	case "$$previous" in ""|killer-instinct|.|..|*/*) ;; *) rm -f "$(APP)/Contents/MacOS/$$previous";; esac
run: all
	open "$(APP)"
# Old .d files name sources from earlier layouts. Ignore them
# exactly once and rebuild every object before adopting the new dependency graph.
LAYOUT_STAMP := $(OUT)/.desktop-directory-layout-v4
ifneq ($(wildcard $(LAYOUT_STAMP)),)
-include $(wildcard $(OUT)/*.d)
endif
.PHONY: all assets run

$(OUT)/combat.o $(OUT)/fighters.o $(OUT)/state.o: $(addprefix $(ROOT)/core/generated/,fighter_stream_data.h fighter_stream_native_cinematics.h)
$(OUT)/combat.o: $(ROOT)/build/generated/combat_data.h
$(OUT)/commands.o: $(ROOT)/build/generated/command_data.h
$(OUT)/cpu_ai_data.o: $(ROOT)/build/generated/cpu_ai_data.h
$(OUT)/game.o $(OUT)/effects.o $(OUT)/hit_effects.o $(OUT)/combat.o $(OUT)/stage.o: $(ROOT)/core/generated/hit_effects_data.h
$(OUT)/movie.o: $(ROOT)/build/generated/victory_audio_data.h
$(OUT)/session.o $(OUT)/ending.o $(OUT)/runtime.o: $(ROOT)/build/generated/ending_data.h
$(OUT)/session.o $(OUT)/runtime.o $(OUT)/attract.o: $(ROOT)/build/generated/attract_data.h
$(OUT)/session.o: $(PORTRAIT_TIMING)
$(OUT)/records_ui.o $(OUT)/session.o: $(ROOT)/build/generated/records_ui_data.h
$(OUT)/attract.o: $(ROOT)/build/generated/attract_overlay_data.h
$(OUT)/stage.o: $(ROOT)/build/generated/ki2_stage_pack.h
$(OUT)/hud.o: $(ROOT)/core/generated/hud_data.h
$(OUT)/fighters.o: $(ROOT)/core/generated/fighter_data.h

$(LAYOUT_STAMP): | $(OUT)
	rm -f "$(OUT)"/*.d
	touch "$@"
$(OBJECTS) $(OUT)/main.o $(OUT)/app_options.o $(addprefix $(OUT)/,$(addsuffix .o,$(DESKTOP_CXX))) $(OUT)/audio_device.o $(OUT)/DCSDecoder.o $(OUT)/DCSDecoderNative.o: $(LAYOUT_STAMP)
