# Shared source layout. Object basenames remain stable for host/test consumers.
CORE_COMPONENTS := ai audio combat effects game render simulation
CORE_DIRS := $(addprefix $(ROOT)/core/,$(CORE_COMPONENTS))
CORE_SOURCES := $(foreach dir,$(CORE_DIRS),$(wildcard $(dir)/*.c))
CORE_NAMES := $(basename $(notdir $(CORE_SOURCES)))
ifneq ($(words $(CORE_NAMES)),$(words $(sort $(CORE_NAMES))))
$(error Core source basenames must be unique)
endif
vpath %.c $(CORE_DIRS)
