# PR gate. Register only deterministic tests with checkout-owned inputs here.
PYTHON ?= python3
UNIT_DIR ?= $(CURDIR)/build/unit-tests
UNIT_HOST := $(if $(filter Windows_NT,$(OS)),windows,$(shell uname -s | tr A-Z a-z))
UNIT_PLATFORM := $(if $(filter darwin,$(UNIT_HOST)),macos,$(UNIT_HOST))
UNIT_PLATFORMS := core n64 macos linux windows
include $(CURDIR)/warnings.mk
UNIT_CFLAGS := -std=gnu11 -O2 -g -ffp-contract=off -frounding-math $(KI_C_WARNINGS)
UNIT_SANITIZERS ?= $(if $(filter windows,$(UNIT_HOST)),,-fsanitize=address,undefined -fno-sanitize-recover=all)
UNIT_EXE := $(if $(filter windows,$(UNIT_HOST)),.exe)

UNIT_CORE_SOURCES := core/game/game.c core/game/state.c core/combat/commands.c \
                    core/simulation/simulation.c core/simulation/animation.c \
                    core/effects/effects.c core/render/palette_commands.c \
                    core/audio/character_sound.c core/audio/character_sound_data.c \
                    core/audio/character_sound_call.c
UNIT_RECORDS_SOURCES := tests/unit/desktop/records.c runtime/records.c
UNIT_RECORDS_INCLUDES := -I. -Iplatform/desktop/game
UNIT_SDL_SOURCES := $(UNIT_RECORDS_SOURCES) platform/desktop/shared/sdl/records_store.c \
                    platform/desktop/shared/sdl/files.c
UNIT_SDL_FLAGS := -DKI_SDL_HOST -DSDL_MAIN_HANDLED

.PHONY: test-unit test-unit-desktop $(addprefix test-unit-,$(UNIT_PLATFORMS))

ifeq ($(strip $(PLATFORM)),)
test-unit: test-unit-core test-unit-n64 test-unit-$(UNIT_PLATFORM)
else ifneq ($(and $(filter 1,$(words $(PLATFORM))),$(filter $(PLATFORM),$(UNIT_PLATFORMS))),)
test-unit: test-unit-core test-unit-$(PLATFORM)
else
test-unit:
	@printf '%s\n' 'Choose PLATFORM=core, n64, macos, linux, or windows.' >&2
	@exit 2
endif

# The core tables come from the CI stand-ins (tools/ci/synthetic_inputs.py),
# even in a checkout that has the real ones.
UNIT_CORE_TABLES = -iquote "$(SYNTHETIC)/include"

test-unit-core: synthetic-headers | $(UNIT_DIR)
	@set -eu; out=$$(mktemp -d "$(UNIT_DIR)/core.XXXXXX"); \
	trap 'rm -rf "$$out"' EXIT; \
	mkdir -p "$$out/build/generated"; \
	cp tests/unit/fixtures/generated/*.h "$$out/build/generated/"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -iquote "$$out" $(UNIT_CORE_TABLES) -I. \
		tests/unit/core/combat.c $(UNIT_CORE_SOURCES) -lm -o "$$out/combat$(UNIT_EXE)"; \
	"$$out/combat$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -iquote "$$out" $(UNIT_CORE_TABLES) -I. \
		tests/unit/core/practice.c runtime/practice.c runtime/session.c runtime/records.c $(UNIT_CORE_SOURCES) -lm \
		-o "$$out/practice$(UNIT_EXE)"; \
	"$$out/practice$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -iquote "$$out" $(UNIT_CORE_TABLES) -I. \
		tests/unit/core/selection.c runtime/session.c runtime/records.c -lm -o "$$out/selection$(UNIT_EXE)"; \
	"$$out/selection$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. tests/unit/core/audio.c -o "$$out/audio$(UNIT_EXE)"; \
	"$$out/audio$(UNIT_EXE)"
	$(PYTHON) tools/dev/check_runtime_boundaries.py
	$(PYTHON) tools/dev/check_local_paths.py
	$(PYTHON) tools/dev/check_stages.py
	$(PYTHON) tests/tools/test_verify_refactor.py -v
	$(PYTHON) tests/tools/test_verify_python_syntax.py -v
	$(PYTHON) tests/tools/test_program_image.py -v
	$(PYTHON) tests/tools/test_ram_snapshots.py -v
	$(PYTHON) tests/tools/test_ki2_stage_pack.py -v
	$(PYTHON) tests/tools/test_asset_setup.py -v
	$(PYTHON) tests/tools/test_build_packs.py -v
	$(if $(wildcard build/asset-python/bin/python3),build/asset-python/bin/python3,$(PYTHON)) tests/tools/test_audio_match.py -v

test-unit-n64: synthetic-headers | $(UNIT_DIR)
	@set -eu; out=$$(mktemp -d "$(UNIT_DIR)/n64.XXXXXX"); \
	trap 'rm -rf "$$out"' EXIT; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/runtime/controller-input-alias-check.c -o "$$out/controller$(UNIT_EXE)"; \
	"$$out/controller$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -DKI_N64_RECORDS_TEST -I. -Iplatform/n64/tests/host \
		platform/n64/tests/host/records_eeprom.c platform/n64/src/io/records_store.c \
		platform/n64/src/io/records_compact.c platform/n64/src/io/records_split.c \
		runtime/records.c -o "$$out/records-eeprom$(UNIT_EXE)"; \
	"$$out/records-eeprom$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -DKI_N64_RECORDS_TEST \
		-I. -Iplatform/n64/tests/host platform/n64/tests/host/records_split.c \
		platform/n64/src/io/records_store.c platform/n64/src/io/records_compact.c \
		platform/n64/src/io/records_split.c runtime/records.c -o "$$out/records-split$(UNIT_EXE)"; \
	"$$out/records-split$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/audio_clock.c -o "$$out/audio-clock$(UNIT_EXE)"; \
	"$$out/audio-clock$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) $(UNIT_CORE_TABLES) -I. \
		platform/n64/tests/host/scaled_sprite_clip.c -o "$$out/scaled-clip$(UNIT_EXE)"; \
	"$$out/scaled-clip$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/fighter_rows.c -o "$$out/fighter-rows$(UNIT_EXE)"; \
	"$$out/fighter-rows$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/fighter_body_texture.c \
		platform/n64/src/render/fighters/fighter_body_texture.c -o "$$out/body-texture$(UNIT_EXE)"; \
	"$$out/body-texture$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/effect_frame_cache.c -o "$$out/effect-frame-cache$(UNIT_EXE)"; \
	"$$out/effect-frame-cache$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/status_trail_rows.c -o "$$out/trail-rows$(UNIT_EXE)"; \
	"$$out/trail-rows$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/diagnostic_hooks.c -o "$$out/hooks$(UNIT_EXE)"; \
	"$$out/hooks$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -Iplatform/n64/tests/host/background_mock -I. \
		platform/n64/tests/host/background_raw.c platform/n64/src/arenas/flat/background_controls.c \
		-o "$$out/background-raw$(UNIT_EXE)"; \
	"$$out/background-raw$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/packed_stage_warp.c -o "$$out/packed-warp$(UNIT_EXE)"; \
	"$$out/packed-warp$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/impact_spark_runs.c -o "$$out/spark-runs$(UNIT_EXE)"; \
	"$$out/spark-runs$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. \
		platform/n64/tests/host/cinematic_frame_window.c -o "$$out/cinematic-frame-window$(UNIT_EXE)"; \
	"$$out/cinematic-frame-window$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) $(UNIT_CORE_TABLES) -I. \
		platform/n64/tests/host/practice_checkpoint.c -o "$$out/practice-checkpoint$(UNIT_EXE)"; \
	"$$out/practice-checkpoint$(UNIT_EXE)"
	@set -eu; out=$$(mktemp -d "$(UNIT_DIR)/shadow-trails.XXXXXX"); trap 'rm -rf "$$out"' EXIT; \
		$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -iquote platform/n64/tests/host/shadow_profile $(UNIT_CORE_TABLES) -I. \
		platform/n64/tests/host/shadow_trails.c platform/n64/src/render/effects/shadow_trails.c \
		-o "$$out/test$(UNIT_EXE)"; "$$out/test$(UNIT_EXE)"
	$(PYTHON) platform/n64/tests/hardware/test_upload_summercart.py -v
	$(PYTHON) platform/n64/tests/hardware/test_consoles.py -v
	$(PYTHON) platform/n64/tests/host/test_audit_conditionals.py -v
	$(PYTHON) platform/n64/tools/audit_conditionals.py --check
	$(PYTHON) platform/n64/tests/host/test_fight_explorer.py -v
	$(PYTHON) platform/n64/tests/host/test_verify_frames.py -v
	$(PYTHON) platform/n64/tests/host/test_startup_values.py -v
	$(PYTHON) platform/n64/tests/host/test_playable_assets.py -v

test-unit-desktop: synthetic-headers | $(UNIT_DIR)
	@set -eu; out=$$(mktemp -d "$(UNIT_DIR)/desktop.XXXXXX"); \
	trap 'rm -rf "$$out"' EXIT; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) $(UNIT_CORE_TABLES) -I. tests/unit/desktop/sound_test.c \
		-o "$$out/sound-test$(UNIT_EXE)"; \
	"$$out/sound-test$(UNIT_EXE)"; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) -I. tests/unit/desktop/controls.c \
		platform/desktop/shared/controls.c -o "$$out/controls$(UNIT_EXE)"; \
	"$$out/controls$(UNIT_EXE)"
	$(PYTHON) tests/presentation/test_content.py -v \
		PresentationContentTests.test_repackaging_removes_old_remix_files \
		PresentationContentTests.test_missing_declared_assets_and_missing_packs_fail_instead_of_falling_back \
		PresentationContentTests.test_packaging_plays_the_original_for_a_pack_with_no_files \
		PresentationContentTests.test_a_music_cue_whose_file_is_missing_plays_the_original \
		PresentationContentTests.test_truncated_wrong_width_and_empty_wav_rejected
	$(PYTHON) tests/presentation/test_stage_packs.py -v \
		StagePackTests.test_relocated_pack_keeps_runtime_paths_and_catalog_order \
		StagePackTests.test_pack_without_payloads_keeps_the_catalog_and_copies_nothing \
		StagePackTests.test_corrupt_or_missing_payload_does_not_write_partial_outputs \
		StagePackTests.test_reordered_catalog_and_escaping_asset_paths_reject

test-unit-macos: test-unit-desktop | $(UNIT_DIR)
	@set -eu; out=$$(mktemp -d "$(UNIT_DIR)/macos.XXXXXX"); \
	trap 'rm -rf "$$out"' EXIT; \
	xcrun clang $(UNIT_CFLAGS) -x objective-c -fobjc-arc $(UNIT_RECORDS_INCLUDES) \
		$(UNIT_RECORDS_SOURCES) platform/desktop/macos/records_store.m \
		-framework Foundation -o "$$out/records"; \
	"$$out/records" "$$out/records.json"; \
	xcrun clang $(UNIT_CFLAGS) -fobjc-arc $(UNIT_RECORDS_INCLUDES) \
		tests/macos/arcade_options.m platform/desktop/shared/app_options.m platform/desktop/game/app_trace.c \
		-Wl,-dead_strip -framework Foundation -o "$$out/arcade-options"; \
	"$$out/arcade-options"

test-unit-linux: test-unit-desktop | $(UNIT_DIR)
	@set -eu; out=$$(mktemp -d "$(UNIT_DIR)/linux.XXXXXX"); \
	trap 'rm -rf "$$out"' EXIT; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_SANITIZERS) $(UNIT_RECORDS_INCLUDES) $(UNIT_SDL_FLAGS) $$(pkg-config --cflags sdl2) \
		$(UNIT_SDL_SOURCES) platform/desktop/linux/files.c $$(pkg-config --libs sdl2) -o "$$out/records"; \
	"$$out/records" "$$out/records.json"

test-unit-windows: test-unit-desktop | $(UNIT_DIR)
ifeq ($(UNIT_HOST),windows)
	@set -eu; out=$$(mktemp -d "$(UNIT_DIR)/windows.XXXXXX"); \
	trap 'rm -rf "$$out"' EXIT; \
	$(CC) $(UNIT_CFLAGS) $(UNIT_RECORDS_INCLUDES) $(UNIT_SDL_FLAGS) $$(pkg-config --cflags sdl2) \
		$(UNIT_SDL_SOURCES) platform/desktop/windows/files.c $$(pkg-config --libs sdl2) -o "$$out/records.exe"; \
	"$$out/records.exe" "$$out/records.json"
else
	@set -eu; out=$$(mktemp -d "$(UNIT_DIR)/windows.XXXXXX"); \
	trap 'rm -rf "$$out"' EXIT; \
	$(or $(CROSS),x86_64-w64-mingw32-)gcc $(UNIT_CFLAGS) $(UNIT_RECORDS_INCLUDES) $(UNIT_SDL_FLAGS) \
		-I"$(VERIFY_SDL_SDK)/include/SDL2" $(UNIT_SDL_SOURCES) platform/desktop/windows/files.c \
		"$(VERIFY_SDL_SDK)/lib/libSDL2.dll.a" -o "$$out/records.exe"; \
	cp "$(VERIFY_SDL_SDK)/bin/SDL2.dll" "$$out"; \
	(cd "$$out" && WINEDEBUG=-all $(WINDOWS_RUNNER) ./records.exe records.json)
endif

$(UNIT_DIR):
	mkdir -p "$@"
