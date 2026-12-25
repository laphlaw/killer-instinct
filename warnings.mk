# Compiler warnings for the project's own C and C++ code. Code from elsewhere
# (third_party/, platform/n64/third_party/, libdragon and Tiny3D, and the files
# that only include them) keeps its own settings.
#
# Left out, because here they report correct code:
#   -Wcast-qual             libdragon and Tiny3D take non-const pointers to
#                           data the game keeps const
#   -Wmissing-declarations  the N64 --wrap targets and the hooks defined in
#   -Wmissing-prototypes    .inc files are global on purpose, and making them
#                           static would change what GCC inlines in the ROM
#   -Wnull-dereference      depends on the optimizer, and reports paths the
#                           code has already ruled out
#   -Wdouble-promotion      Clang reports floats stored in doubles on purpose
#   -Wvla                   the N64 audio mixer's one variable-length buffer
#                           cannot become fixed without changing the ROM
#   -Wconversion            the arcade logic narrows integers on purpose
#   -Wpedantic              the code uses GNU C on purpose
#
# WERROR=1 makes these warnings errors. CI sets it.
KI_WARNINGS := -Wall -Wextra -Wshadow -Wundef -Wformat=2 -Wpointer-arith
KI_C_WARNINGS := $(KI_WARNINGS) -Wstrict-prototypes -Wwrite-strings
# GCC's C++ front end reports designated initializers that leave fields out,
# which shared C headers use on purpose to zero the rest of a struct.
KI_CXX_WARNINGS := $(KI_WARNINGS) -Wno-missing-field-initializers
ifeq ($(WERROR),1)
KI_C_WARNINGS += -Werror
KI_CXX_WARNINGS += -Werror
endif
