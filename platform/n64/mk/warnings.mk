# The project's warnings, as N64 objects use them. See warnings.mk at the top.
include $(ROOT)/warnings.mk
# libdragon's headers are not clean under these warnings. Its include folder is
# already searched; -isystem only stops GCC from reporting warnings in it, and
# moves it after the project's folders, none of which has a header of the same
# name.
KI_N64_C_WARNINGS = -isystem $(N64_INCLUDEDIR) $(KI_C_WARNINGS) $(KI_N64_WERROR)
KI_N64_CXX_WARNINGS = -isystem $(N64_INCLUDEDIR) $(KI_CXX_WARNINGS) $(KI_N64_WERROR)
# The SDK keeps unused code and deprecated calls from failing a build. WERROR=1
# fails on them too. Not unused-const-variable: naming it would also report the
# tables in generated headers that a file does not use.
ifeq ($(WERROR),1)
KI_N64_WERROR := $(addprefix -Werror=,unused-variable unused-but-set-variable unused-function \
    unused-parameter unused-but-set-parameter unused-label unused-local-typedefs \
    deprecated-declarations)
endif
