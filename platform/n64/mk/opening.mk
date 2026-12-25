# The compressed logo modules share the linked Tiny3D toolkit with
# the Chicago Rooftop fall renderer.
OPENING_LOGOS := rare nintendo ultra ki
include $(N64)/mk/logo3d.mk
CHICAGO_ROOFTOP := $(N64)/src/arenas/chicago_rooftop
OPENING_ROOT := opening-root.ready
OPENING_FILES := $(ROM).msym
OPENING_PACK_FLAGS := --no-symbols
N64_CFLAGS += -I$(OPENING_MEDIA)
N64_LDFLAGS += --wrap=scratch_memalign --wrap=scratch_free
OBJECTS += arcade_opening.o chicago_rooftop_painter.o
$(ROM).elf: arcade_opening.o chicago_rooftop_painter.o $(T3D_DIR)/build/libt3d.a
arcade_opening.o: $(OPENING_MEDIA)/arcade_opening.c

chicago_rooftop_painter.o: $(CHICAGO_ROOFTOP)/chicago_rooftop_painter.c $(T3D_DIR)/build/libt3d.a
chicago_rooftop_painter.o: LOCAL_FLAGS += -Os -G 0 -I$(T3D_DIR)/src

$(OPENING_ROOT): $(N64)/mk/opening.mk $(OPENING_DSOS)
	rm -f opening-root/opening/t3d.dso opening-root/opening-83.h264 opening-root/opening-voice.ulaw
	@touch $@

$(PLAYABLE_DFS) $(CARTRIDGE_CINEMATICS_HEADER): $(OPENING_ROOT)
$(ROM).externs: $(OPENING_DSOS)
$(ROM).elf: $(ROM).externs
$(ROM).msym: $(ROM).elf $(ROM).externs
$(GAME_ROMS): $(ROM).msym
