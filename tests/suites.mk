# Developer verification entry points. Build targets remain usable independently.
VERIFY_DIR ?= $(CURDIR)/build/verification
VERIFY_PLATFORMS := n64 macos linux windows
VERIFY_MACOS_OUT := $(abspath $(or $(OUT),build/macos))
VERIFY_LINUX_OUT := $(abspath $(or $(OUT),build/linux))
VERIFY_WINDOWS_OUT := $(abspath $(or $(OUT),build/windows))
VERIFY_DESKTOP_RESOURCES := $(abspath $(or $(DESKTOP_RESOURCES),build/desktop/Resources))
VERIFY_SDL_SDK := $(abspath $(or $(SDL2_SDK),$(VERIFY_WINDOWS_OUT)/deps/SDL2-2.32.10))/x86_64-w64-mingw32
WINDOWS_RUNNER ?= $(if $(filter Windows_NT,$(OS)),,wine)

# A prepared bundle can be supplied on runner machines. With the default
# paths, build the bundle before compiling or packaging the SDL host.
ifeq ($(origin DESKTOP_RESOURCES),undefined)
ifneq ($(filter verify-linux verify-linux-e2e,$(MAKECMDGOALS)),)
linux: desktop-assets
endif
ifeq ($(origin WINDOWS_RESOURCES),undefined)
ifneq ($(filter verify-windows verify-windows-e2e,$(MAKECMDGOALS)),)
windows: desktop-assets
endif
endif
endif

.PHONY: verify verify-common verify-common-unit verify-common-integration verify-desktop-unit \
        $(addprefix verify-,$(VERIFY_PLATFORMS)) \
        $(addsuffix -unit,$(addprefix verify-,$(VERIFY_PLATFORMS))) \
        $(addsuffix -e2e,$(addprefix verify-,$(VERIFY_PLATFORMS)))

ifeq ($(words $(PLATFORM)),1)
VERIFY_PLATFORM := $(filter $(VERIFY_PLATFORMS),$(PLATFORM))
endif

ifneq ($(VERIFY_PLATFORM),)
verify: verify-common
	$(MAKE) verify-$(VERIFY_PLATFORM)
else
verify:
	@printf '%s\n' 'Choose PLATFORM=n64, macos, linux, or windows.' >&2
	@exit 2
endif

# Compare this commit's programs with its base. BASE, HEAD and VERIFY_ARGS are optional.
.PHONY: verify-refactor verify-identical
verify-identical: verify-refactor
verify-refactor:
	$(PYTHON) tools/verify/refactor.py $(if $(BASE),--base "$(BASE)") $(if $(HEAD),--head "$(HEAD)") $(VERIFY_ARGS)

.PHONY: verify-release
verify-release: export RELEASE_MAKE := $(MAKE)
verify-release:
	$(PYTHON) tools/ki-builder/verify_release.py

verify-common: verify-common-unit verify-common-integration

verify-common-unit: test-unit-core

verify-common-integration: $(ARCADE_CORE_HEADERS) | $(VERIFY_DIR)
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/common.XXXXXX"); \
	python3 tools/verify/run_core_ai_tests.py --out "$$out/core" --only \
		native_arcade working_input match_clock match_clock_update danger_expiry \
		eyedol_boss_moves eyedol_ultra projected_hit_effects attract; \
	python3 tools/verify/verify_move_coverage.py --output "$$out/moves"; \
	python3 tools/verify/verify_command_coverage.py --output "$$out/commands"

# Needs the versions in tools/dev/requirements-format.txt on PATH. FIX=1 applies them.
.PHONY: check-format
check-format:
	$(PYTHON) tools/dev/check_format.py $(if $(FIX),--fix)

# T2. Uses the private captures and generated assets described in BUILD.md.
.PHONY: verify-fidelity
verify-fidelity: $(ARCADE_CORE_HEADERS) | $(VERIFY_DIR)
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/fidelity.XXXXXX"); \
	MAKE="$(MAKE)" $(PYTHON) tools/local_config.py -- $(PYTHON) tools/verify/verify_fidelity.py --output "$$out"


verify-n64: verify-n64-unit verify-n64-e2e verify-n64-startup

verify-n64-unit: test-unit-n64

verify-n64-e2e: n64 | $(VERIFY_DIR)
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/n64.XXXXXX"); \
	python3 platform/n64/tests/run_e2e.py --rom "$(N64_GAME_ROM)" --output "$$out/results"
	+$(MAKE) --no-print-directory verify-n64-ending

# The final fight needs a scripted opponent. Keep this ROM separate from the game.
N64_ENDING_OUT ?= $(CURDIR)/build/n64-ending
.PHONY: verify-n64-ending
verify-n64-ending: | $(VERIFY_DIR)
	+$(MAKE) --no-print-directory n64 N64_RELEASE= N64_EVERDRIVE_V25=0 \
		N64_GAME_OUT="$(abspath $(N64_ENDING_OUT))" SESSION_HOOKS="$(CURDIR)/platform/n64/tests/runtime/ending"
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/n64-ending.XXXXXX"); \
	python3 platform/n64/tools/check_ending.py \
		--rom "$(abspath $(N64_ENDING_OUT))/Killer-Instinct.z64" --output "$$out/results"

# Reads the locked startup values from a running game. The game build comes
# first because both builds share generated media.
N64_STARTUP_OUT ?= $(CURDIR)/build/n64-startup-values
.PHONY: verify-n64-startup
verify-n64-startup: n64 | $(VERIFY_DIR)
	+$(MAKE) --no-print-directory n64 N64_RELEASE= N64_GAME_OUT="$(abspath $(N64_STARTUP_OUT))" \
		SESSION_HOOKS="$(CURDIR)/platform/n64/tests/runtime/startup-values"
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/n64-startup.XXXXXX"); \
	python3 platform/n64/tools/check_startup_values.py \
		--rom "$(abspath $(N64_STARTUP_OUT))/Killer-Instinct.z64" --output "$$out/results"

.PHONY: verify-n64-perf verify-n64-vs-perf verify-n64-size
# Shorten fights only in the diagnostic ROM. Keep the game and its saves separate.
N64_VS_PERF_OUT ?= $(CURDIR)/build/n64-vs-perf
verify-n64-vs-perf: | $(VERIFY_DIR)
	+$(MAKE) --no-print-directory n64 N64_RELEASE= N64_EVERDRIVE_V25=0 \
		N64_GAME_OUT="$(abspath $(N64_VS_PERF_OUT))" SESSION_HOOKS="$(CURDIR)/platform/n64/tests/runtime/versus-ladder"
	@set -eu; run=$$(mktemp -d "$(VERIFY_DIR)/n64-vs-perf.XXXXXX"); \
	python3 platform/n64/tools/check_versus_performance.py \
		--rom "$(abspath $(N64_VS_PERF_OUT))/Killer-Instinct.z64" --output "$$run/results"

# Set N64_PERF_PARENT to the parent's results.json. N64_PERF_ACCEPT, N64_PERF_RECORD,
# N64_SIZE_ACCEPT and N64_SIZE_RECORD each take a written reason.
verify-n64-perf: n64 | $(VERIFY_DIR)
	+$(MAKE) --no-print-directory verify-n64-vs-perf
	@set -eu; run=$$(mktemp -d "$(VERIFY_DIR)/n64-perf.XXXXXX"); \
	python3 platform/n64/tools/verify_performance.py --game "$(abspath $(N64_GAME_OUT))" --output "$$run/results" \
	    $(if $(N64_PERF_PARENT),--parent "$(abspath $(N64_PERF_PARENT))") \
	    $(if $(N64_PERF_ACCEPT),--accept "$(N64_PERF_ACCEPT)") $(if $(N64_PERF_RECORD),--record "$(N64_PERF_RECORD)")

verify-n64-size: n64
	@python3 platform/n64/tools/report_size.py --rom "$(N64_GAME_ROM)" --report "$(abspath $(N64_GAME_OUT))/size.json" \
	    $(if $(N64_SIZE_ACCEPT),--accept "$(N64_SIZE_ACCEPT)") $(if $(N64_SIZE_RECORD),--record "$(N64_SIZE_RECORD)")

# Set N64_FRAMES_RECORD to a written reason to record a new baseline.
.PHONY: verify-n64-frames
verify-n64-frames: n64 | $(VERIFY_DIR)
	@set -eu; run=$$(mktemp -d "$(VERIFY_DIR)/n64-frames.XXXXXX"); \
	python3 platform/n64/tools/verify_frames.py --game "$(abspath $(N64_GAME_OUT))" --output "$$run/results" \
	    $(if $(N64_FRAMES_RECORD),--record "$(N64_FRAMES_RECORD)") $(N64_FRAMES_ARGS)

verify-desktop-unit: test-unit-desktop

verify-macos: verify-macos-unit verify-macos-e2e

verify-macos-unit: test-unit-macos

verify-macos-e2e: macos | $(VERIFY_DIR)
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/macos-e2e.XXXXXX"); \
	app="$(VERIFY_MACOS_OUT)/Killer-Instinct.app"; \
	xcrun clang -fobjc-arc -I. -Iplatform/desktop/game \
		tests/macos/presentation_settings.m platform/desktop/macos/presentation_settings.m \
		-framework Foundation -o "$$out/presentation-settings"; \
	"$$out/presentation-settings" "$$app/Contents/Resources/presentation/presets"; \
	python3 tests/desktop/check_package.py macos \
		--executable "$$app/Contents/MacOS/killer-instinct" --output "$$out/package"

verify-linux: verify-linux-unit verify-linux-e2e

verify-linux-unit: test-unit-linux

verify-linux-e2e: linux | $(VERIFY_DIR)
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/linux-e2e.XXXXXX"); \
	python3 tests/desktop/check_package.py linux --executable "$(VERIFY_LINUX_OUT)/killer-instinct" \
		--resources "$(VERIFY_DESKTOP_RESOURCES)" --output "$$out/package"; \
	python3 tests/linux/verify_modern_host.py --executable "$(VERIFY_LINUX_OUT)/killer-instinct" \
		--resources "$(VERIFY_DESKTOP_RESOURCES)" --out "$$out/diagnostics"

verify-windows: verify-windows-unit verify-windows-e2e

verify-windows-unit: test-unit-windows

verify-windows-e2e: windows | $(VERIFY_DIR)
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/windows-e2e.XXXXXX"); \
	python3 tests/desktop/check_package.py windows \
		--executable "$(VERIFY_WINDOWS_OUT)/Killer-Instinct/Killer Instinct.exe" \
		--runner "$(WINDOWS_RUNNER)" --output "$$out/package"

$(VERIFY_DIR):
	mkdir -p "$@"

include tests/unit/suites.mk

include tests/reference/suites.mk
