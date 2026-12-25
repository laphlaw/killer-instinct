# Opt-in checks against retained local captures.
.PHONY: test-reference

test-reference:
	@set -eu; \
	if [ -z "$${ARCADE_REFERENCE_DIR:-}" ] || [ ! -d "$$ARCADE_REFERENCE_DIR" ]; then \
		printf '%s\n' 'Set ARCADE_REFERENCE_DIR to an existing private capture directory.' >&2; exit 2; \
	fi; \
	mkdir -p "$(VERIFY_DIR)"; \
	out=$$(mktemp -d "$(VERIFY_DIR)/arcade-reference.XXXXXX"); \
	printf 'Arcade reference results in %s\n' "$$out"; \
	$(PYTHON) tests/reference/verify_commands.py --output "$$out/commands.json"; \
	$(PYTHON) tests/reference/verify_commands.py --controlled --output "$$out/commands-controlled.json"; \
	$(PYTHON) tests/reference/verify_commands.py --eyedol --output "$$out/commands-eyedol.json"
