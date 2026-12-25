# Compile the games against synthetic stand-ins for the private headers, so a
# fresh clone with no arcade data can check that the code builds. The programs
# this makes cannot play. See tools/ci/synthetic_inputs.py.
#
# The stand-ins stay in their own folder and reach the compiler through
# -iquote, ahead of any real header in build/generated or core/generated. Rules
# that would regenerate a private header from arcade data are skipped with
# make -o.
SYNTHETIC := $(CURDIR)/build/synthetic
SYNTHETIC_QUOTE := -iquote "$(SYNTHETIC)/include"
SYNTHETIC_PRIVATE := $(addprefix $(CURDIR)/build/generated/,combat_data.h command_data.h \
    cpu_ai_data.h victory_audio_data.h) $(ARCADE_CORE_HEADERS) $(ARCADE_COMPACT_CINEMATICS) \
    $(CURDIR)/platform/n64/src/audio/audio_ifft_plan.inc
SYNTHETIC_N64_PRIVATE := $(SYNTHETIC_PRIVATE) arcade_join_prompt.h cartridge_cinematics.h \
    chicago_rooftop_ultra64_data.h .shadow-profile/shadow_trail_profile.h
SYNTHETIC_N64_COMPILERS := N64_CC='$$(N64_GCCPREFIX_TRIPLET)gcc $(SYNTHETIC_QUOTE)' \
    N64_CXX='$$(N64_GCCPREFIX_TRIPLET)g++ $(SYNTHETIC_QUOTE)'
SYNTHETIC_COMPONENTS = -C "$(SYNTHETIC)/n64-components" -f "$(CURDIR)/platform/n64/diagnostics.mk" \
    -f "$(CURDIR)/tools/verify/components.mk" OUT="$(SYNTHETIC)/n64-components" \
    $(SYNTHETIC_N64_COMPILERS) $(addprefix -o ,$(SYNTHETIC_PRIVATE))

.PHONY: synthetic-headers synthetic-linux synthetic-windows synthetic-n64

synthetic-headers:
	$(PYTHON) tools/ci/synthetic_inputs.py --output "$(SYNTHETIC)"

# Link the Linux program.
synthetic-linux: synthetic-headers
	$(MAKE) -f platform/desktop/linux/Makefile OUT="$(SYNTHETIC)/linux" \
	    CC='gcc $(SYNTHETIC_QUOTE)' CXX='g++ $(SYNTHETIC_QUOTE)'

# Link the Windows program, without packaging the resources beside it.
synthetic-windows: synthetic-headers
	$(MAKE) -f platform/desktop/windows/Makefile OUT="$(SYNTHETIC)/windows" \
	    CC='$$(CROSS)gcc $(SYNTHETIC_QUOTE)' CXX='$$(CROSS)g++ $(SYNTHETIC_QUOTE)' \
	    "$(SYNTHETIC)/windows/Killer-Instinct/Killer Instinct.exe"

# Link the N64 game ELF and every component ELF. Packing a ROM needs the assets.
synthetic-n64: synthetic-headers
	@mkdir -p "$(SYNTHETIC)/n64-game" "$(SYNTHETIC)/n64-components"
	$(MAKE) -C "$(SYNTHETIC)/n64-game" -f "$(CURDIR)/platform/n64/mk/playable.mk" \
	    -f "$(CURDIR)/tools/verify/components.mk" \
	    N64_PLAYABLE_ASSETS="$(SYNTHETIC)/n64-playable" OPENING_DATA="$(SYNTHETIC)/opening" \
	    $(SYNTHETIC_N64_COMPILERS) $(addprefix -o ,$(SYNTHETIC_N64_PRIVATE)) Killer-Instinct.elf
	@set -eu; \
	names=$$($(MAKE) -pRrq $(SYNTHETIC_COMPONENTS) 2>/dev/null | \
	    sed -n 's/^\(\.\/\)\{0,1\}\(ki-[A-Za-z0-9_-]*\.elf\):.*/\2/p' | sort -u); \
	test -n "$$names"; \
	$(MAKE) $(SYNTHETIC_COMPONENTS) $$names

# The T2 fidelity checks that pass without arcade data. The core tests link the
# shared core built with the synthetic tables; these host checks need no
# generated input. The rest of verify-fidelity needs the private captures,
# and check_frame_normalize and check_layered_panorama need macOS (xcrun).
# CPATH puts the synthetic headers after the checkout, so a checkout that has
# the real headers tests with those.
SYNTHETIC_CORE_TESTS := simulation_phase random direct cinder_embers projected_particles \
    projected_resource_depth castle_rooftop_crossover_axis
SYNTHETIC_HOST_CHECKS := test_audio_exact_hardware_runner check_audio_clock check_asset_backend \
    test_core_paths check_cart64_backend check_audio_twiddle check_background_half_domain_host \
    check_rooftop_clip
.PHONY: synthetic-fidelity
synthetic-fidelity: synthetic-headers | $(VERIFY_DIR)
	@set -eu; out=$$(mktemp -d "$(VERIFY_DIR)/synthetic-fidelity.XXXXXX"); \
	CPATH="$(SYNTHETIC)/include$${CPATH:+:$$CPATH}" $(PYTHON) tools/verify/run_core_ai_tests.py --out "$$out/core" \
	    --only $(SYNTHETIC_CORE_TESTS); \
	$(PYTHON) tools/verify/run_host_checks.py --output "$$out/host" --only $(SYNTHETIC_HOST_CHECKS)
