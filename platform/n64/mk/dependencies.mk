# GCC -MP covers removed headers, but omits the main translation unit.
# Ignore stale dependency lists when a source moves and recompile that object.
N64_DEP_FILES := $(wildcard *.d)
ifneq ($(N64_DEP_FILES),)
N64_MOVED_DEPS := $(shell python3 $(ROOT)/platform/n64/mk/moved_dependencies.py $(N64_DEP_FILES))
ifneq ($(N64_MOVED_DEPS),)
.PHONY: n64-source-moved
$(N64_MOVED_DEPS:.d=.o): n64-source-moved
endif
-include $(filter-out $(N64_MOVED_DEPS),$(N64_DEP_FILES))
endif
