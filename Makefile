# Native Mac development is the default. Build the N64 game explicitly.
.DEFAULT_GOAL := macos

# Load machine paths before make resolves prerequisites. Keep settings out of
# makefile syntax so spaces and special characters in paths survive unchanged.
BUILD_GOALS := setup check-assets macos-from-assets all macos run linux linux-run windows desktop-assets n64 n64-release-64 verify-release
goals := $(or $(MAKECMDGOALS),$(.DEFAULT_GOAL))
ifeq ($(MAKELEVEL)$(filter-out $(BUILD_GOALS),$(goals)),0)
.PHONY: $(goals) configured-build
$(goals): configured-build
configured-build:
	+@python3 tools/local_config.py -- "$(MAKE)" --no-print-directory $(goals)
else

.PHONY: macos-from-assets
macos-from-assets:
	@test -n "$$ASSET_DIR" || { echo "Set ASSET_DIR to your asset folder" >&2; exit 1; }
	python3 tools/assets/setup.py --target desktop
	$(MAKE) macos ARCADE_ROM_DIR="$(CURDIR)/build/arcade/kinst" ARCADE_DISK="$(CURDIR)/build/arcade/kinst.raw"

.PHONY: setup check-assets
setup check-assets:
	python3 tools/assets/setup.py --target "$(or $(TARGET),all)" $(if $(filter check-assets,$@),--check)

.PHONY: all macos linux linux-run windows desktop-assets run n64 n64-clean clean audit-cinematics verify-moves verify-commands verify-controllers arcade-program arcade-ram
all: macos
ifeq ($(KI_CASTLE_CLOCK),1)
macos run: cpu-ai-clock-assets
endif
ifeq ($(origin DESKTOP_RESOURCES),undefined)
macos run: desktop-assets
MAC_RESOURCES := DESKTOP_RESOURCES="$(CURDIR)/build/desktop/Resources"
endif
macos:
	$(MAKE) -f platform/desktop/macos/Makefile $(MAC_RESOURCES)
linux:
	$(MAKE) -f platform/desktop/linux/Makefile
linux-run:
	$(MAKE) -f platform/desktop/linux/Makefile run
windows:
	$(MAKE) -f platform/desktop/windows/Makefile
desktop-assets:
	$(MAKE) -f platform/desktop/shared/assets.mk desktop-assets
ifneq ($(filter desktop-assets,$(MAKECMDGOALS)),)
macos run windows linux linux-run: desktop-assets
endif
run:
	$(MAKE) -f platform/desktop/macos/Makefile run $(MAC_RESOURCES)
N64_PLAYABLE_ASSETS ?= $(CURDIR)/assets/generated/n64-playable
N64_GAME_OUT ?= $(CURDIR)/build/n64-game
N64_CART_SUFFIX := $(if $(filter 1,$(N64_EVERDRIVE_V25)),-ED-v2.5)
N64_GAME_ROM := $(abspath $(N64_GAME_OUT))/Killer-Instinct$(N64_CART_SUFFIX).z64
N64_MEDIA_DIR := $(CURDIR)/build/n64-media
GMAKE ?= $(MAKE)
N64_FMV_CATALOG ?= $(CURDIR)/platform/n64/tools/packaging/cart64_fmv_catalog.json
N64_FMV_STREAMS ?= $(N64_MEDIA_DIR)/streams
N64_FMV_BUILD_STREAMS := $(N64_FMV_STREAMS)
ifeq ($(N64_FMV_STREAMS),$(N64_MEDIA_DIR)/streams)
N64_FMV_BUILD_STREAMS := $(or $(wildcard $(N64_FMV_STREAMS)),$(wildcard $(CURDIR)/build/n64-cart64-fmv/streams),$(N64_FMV_STREAMS))
endif
N64_FMV_ATTRACT_FRAMES_DIR ?= $(CURDIR)/assets/generated/selection
N64_FMV_ATTRACT_MPEG1_DEFAULT := $(CURDIR)/build/n64-media/attract-mpeg1
N64_FMV_ATTRACT_MPEG1 ?= $(N64_FMV_ATTRACT_MPEG1_DEFAULT)
N64_FMV_VERSUS_MPEG1_DEFAULT := $(CURDIR)/build/n64-media/versus-mpeg1
N64_FMV_VERSUS_MPEG1 ?= $(N64_FMV_VERSUS_MPEG1_DEFAULT)
N64_FMV_VERSUS_FRAMES_DIR ?= $(N64_FMV_ATTRACT_FRAMES_DIR)
ifeq ($(abspath $(N64_FMV_ATTRACT_MPEG1)),$(N64_FMV_ATTRACT_MPEG1_DEFAULT))
N64_ATTRACT_STREAMS := $(addprefix $(N64_FMV_ATTRACT_MPEG1_DEFAULT)/attract-,$(addsuffix .m1v,01 03 05 06 07 08 09 10 11 12 13 14 15))
$(N64_ATTRACT_STREAMS) &: $(N64_FMV_ATTRACT_FRAMES_DIR)/attract-frames.bin $(N64_FMV_CATALOG) platform/n64/tools/packaging/encode_cart64_fmv.py
	python3 platform/n64/tools/packaging/encode_cart64_fmv.py --attract-mpeg1 --frames "$(N64_FMV_ATTRACT_FRAMES_DIR)" \
	    --catalog "$(N64_FMV_CATALOG)" --output "$(N64_FMV_ATTRACT_MPEG1)"
endif
ifeq ($(abspath $(N64_FMV_VERSUS_MPEG1)),$(N64_FMV_VERSUS_MPEG1_DEFAULT))
N64_VERSUS_STREAMS := $(addprefix $(N64_FMV_VERSUS_MPEG1_DEFAULT)/selection-,$(addsuffix .m1v,00 01 02 03 04 05 06 07 08 09 10))
$(N64_VERSUS_STREAMS) &: $(N64_FMV_VERSUS_FRAMES_DIR)/selection-frames.bin $(N64_FMV_CATALOG) platform/n64/tools/packaging/encode_cart64_fmv.py
	python3 platform/n64/tools/packaging/encode_cart64_fmv.py --versus-mpeg1 --frames "$(N64_FMV_VERSUS_FRAMES_DIR)" \
	    --catalog "$(N64_FMV_CATALOG)" --output "$(N64_FMV_VERSUS_MPEG1)"
endif
.PHONY: n64-playable-assets n64-cart64-fmv-media n64-release-64 verify-n64-controls

n64-release-64: n64

ifeq ($(N64_RELEASE),1)
include version.mk
N64_RELEASE_ROM := $(abspath $(N64_GAME_OUT))/Killer-Instinct$(N64_CART_SUFFIX)-N64-v$(KI_VERSION).z64
endif

n64: $(N64_ATTRACT_STREAMS) $(N64_VERSUS_STREAMS)
	@mkdir -p "$(N64_GAME_OUT)"
	+$(GMAKE) -C "$(N64_GAME_OUT)" -f "$(CURDIR)/platform/n64/mk/playable.mk" "$(notdir $(N64_GAME_ROM))" \
	    N64_PLAYABLE_ASSETS="$(abspath $(N64_PLAYABLE_ASSETS))" N64_FMV_CATALOG="$(abspath $(N64_FMV_CATALOG))" \
	    N64_FMV_STREAMS="$(abspath $(N64_FMV_BUILD_STREAMS))" N64_FMV_ATTRACT_MPEG1="$(abspath $(N64_FMV_ATTRACT_MPEG1))" \
	    N64_FMV_VERSUS_MPEG1="$(abspath $(N64_FMV_VERSUS_MPEG1))" \
	    N64_FINISHER_REPLAYS="$(if $(strip $(N64_FINISHER_REPLAYS)),$(abspath $(N64_FINISHER_REPLAYS)))"
	@printf '%s\n' "$(N64_GAME_ROM)"
ifeq ($(N64_EVERDRIVE_V25),1)
	@echo "EverDrive 64 v2.5: add Q7=2 to ED64/save_db.txt. Reset to the menu before power-off."
endif
ifeq ($(N64_RELEASE),1)
	@set -eu; \
	staged=$$(mktemp "$(N64_RELEASE_ROM).XXXXXX"); \
	trap 'rm -f "$$staged"' 0; \
	cp -p "$(N64_GAME_ROM)" "$$staged"; \
	mv -f "$$staged" "$(N64_RELEASE_ROM)"; \
	printf '%s\n' "$(N64_RELEASE_ROM)"
endif

verify-n64-controls: n64
	@set -eu; \
	run=$$(mktemp -d "$(abspath $(N64_GAME_OUT))/controls.XXXXXX"); \
	python3 platform/n64/tools/check_current_controls.py --rom "$(N64_GAME_ROM)" --output "$$run/results"; \
	printf '%s\n' "$$run/results/acceptance.json"

n64-cart64-fmv-media:
	@test -n "$(N64_FMV_FRAMES)" || { echo "Set N64_FMV_FRAMES to the original-color frame cache directory"; exit 1; }
	python3 platform/n64/tools/packaging/encode_cart64_fmv.py --frames "$(N64_FMV_FRAMES)" \
	    --catalog "$(N64_FMV_CATALOG)" --output "$(N64_FMV_STREAMS)"

n64-playable-assets:
	@test -n "$(N64_ASSET_SOURCE)" || { echo "Set N64_ASSET_SOURCE to the directory containing the verified full-playable assets"; exit 1; }
	python3 platform/n64/tools/packaging/playable_assets.py "$(N64_PLAYABLE_ASSETS)" --import-from "$(N64_ASSET_SOURCE)"

n64-clean:
	rm -rf "$(N64_GAME_OUT)"
audit-cinematics:
	python3 tools/verify/audit_cinematic_coverage.py --output build/cinematic-coverage/audit.json
verify-moves:
	python3 tools/verify/verify_move_coverage.py --output build/cinematic-coverage/move-matrix
verify-commands:
	python3 tools/verify/verify_command_coverage.py --output build/cinematic-coverage/command-matrix
verify-controllers:
	python3 tools/verify/verify_command_coverage.py --controller --output build/cinematic-coverage/controller-matrix
clean:
	rm -rf build/macos

include tools/assets/arcade.mk
ifneq ($(filter check-shadow-profile update-shadow-profile,$(MAKECMDGOALS)),)
include platform/n64/mk/shadow_trails.mk
endif
arcade-program: $(ARCADE_PROGRAM)
arcade-ram: $(ARCADE_RAM)

include tests/suites.mk
include tools/ci/synthetic.mk

endif
