# Record the effective configuration. A change rebuilds every object, so one
# output directory never mixes objects from two configurations.
BUILD_CONFIG := build-config.txt
define BUILD_CONFIG_TEXT
C $(N64_CFLAGS)
CXX $(N64_CXXFLAGS)
WARN $(KI_N64_C_WARNINGS) / $(KI_N64_CXX_WARNINGS)
RSP $(RSPASFLAGS)
LD $(N64_LDFLAGS)
SELECT $(BOOT_POLICY)
OBJECTS $(OBJECTS)
endef
# The output directory is usually inside the checkout, so replace it first.
BUILD_CONFIG_LINES := $(subst $(ROOT),@ROOT@,$(subst $(CURDIR),@OUT@,$(BUILD_CONFIG_TEXT)))
ifneq ($(MAKECMDGOALS),clean)
ifneq ($(strip $(file <$(BUILD_CONFIG))),$(strip $(BUILD_CONFIG_LINES)))
$(file >$(BUILD_CONFIG),$(BUILD_CONFIG_LINES))
endif
endif
$(OBJECTS) $(addprefix opening-obj/,$(addsuffix .o,$(OPENING_LOGOS))) $(ROM).elf: $(BUILD_CONFIG)
$(BUILD_CONFIG):

# Only main.o depends on the session hooks, so a diagnostic can borrow the rest.
SESSION_HOOKS_STAMP := session-hooks.txt
ifneq ($(strip $(file <$(SESSION_HOOKS_STAMP))),$(strip $(SESSION_HOOKS)))
$(file >$(SESSION_HOOKS_STAMP),$(SESSION_HOOKS))
endif
main.o: $(SESSION_HOOKS_STAMP)
$(SESSION_HOOKS_STAMP):

# Objects borrowed from another build must come from the same configuration.
ifneq ($(PLAYABLE_PARENT),)
ifneq ($(strip $(file <$(PLAYABLE_PARENT)/$(BUILD_CONFIG))),$(strip $(BUILD_CONFIG_LINES)))
$(error Parent objects in $(PLAYABLE_PARENT) use a different build configuration)
endif
endif
