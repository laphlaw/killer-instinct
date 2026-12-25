# Link the N64 component ELFs without packing their ROMs, which need test data
# that a fresh checkout does not have. The SDK attaches these compiler settings
# to .z64 targets; attach the same ones to the ELFs.
%.elf: CC = $(N64_CC)
%.elf: CXX = $(N64_CXX)
%.elf: AS = $(N64_AS)
%.elf: LD = $(N64_LD)
%.elf: CFLAGS += $(N64_CFLAGS)
%.elf: CXXFLAGS += $(N64_CXXFLAGS)
%.elf: ASFLAGS += $(N64_ASFLAGS)
%.elf: RSPASFLAGS += $(N64_RSPASFLAGS)
%.elf: LDFLAGS += $(N64_LDFLAGS)
