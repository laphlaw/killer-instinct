# Build the selected opening modules for the game or a standalone logo ROM.
OPENING_DATA ?= $(N64)/assets/opening
T3D_DIR := $(CURDIR)/opening-t3d
OPENING_MEDIA := $(N64)/src/frontend/media
T3D_PATCH := $(N64)/third_party/tiny3d/chicago_rooftop.patch
OPENING_DSOS := $(addprefix opening-root/opening/,$(addsuffix .dso,$(OPENING_LOGOS)))

$(T3D_DIR)/build/libt3d.a: $(N64)/mk/sdk.mk $(T3D_PATCH) $(T3D_SRC)/Makefile
	rm -rf "$(T3D_DIR)" && mkdir -p "$(T3D_DIR)"
	cp -R $(T3D_SRC)/Makefile $(T3D_SRC)/src "$(T3D_DIR)/"
ifndef KI_MAC_BUNDLE
	cd "$(T3D_DIR)" && patch -s -f -p1 -F 0 < "$(T3D_PATCH)"
endif
	$(MAKE) -C "$(T3D_DIR)" build/libt3d.a

OPENING_CFLAGS = $(N64_CFLAGS) -G 0 -DN64_DSO -I$(T3D_DIR)/src \
    -I$(OPENING_DATA)/rare -I$(OPENING_DATA)/logo3d -I$(OPENING_DATA)/u64hd -I$(OPENING_DATA)/ki
opening-obj/rare.o: $(OPENING_MEDIA)/rare_logo3d.c $(OPENING_DATA)/rare/rare_logo3d_data.h
opening-obj/nintendo.o: $(OPENING_MEDIA)/nintendo_logo3d.c $(OPENING_DATA)/logo3d/nintendo_logo3d_data.h
opening-obj/ultra.o: $(OPENING_MEDIA)/ultra64hd_logo3d.c $(OPENING_MEDIA)/ultra64hd_logo3d.h $(OPENING_DATA)/u64hd/ultra64hd_logo3d_data.h
opening-obj/ki.o: $(OPENING_MEDIA)/ki_logo3d.c $(OPENING_DATA)/ki/ki_logo3d_data.h
$(addprefix opening-obj/,$(addsuffix .o,$(OPENING_LOGOS))): $(T3D_DIR)/build/libt3d.a
	@mkdir -p opening-obj
	$(N64_CC) $(OPENING_CFLAGS) $(KI_N64_C_WARNINGS) -c $(filter %.c,$^) -o $@

opening-root/opening/%.dso: opening-obj/%.o
	@mkdir -p opening-root/opening opening-elf
	$(N64_LD) $(N64_DSOLDFLAGS) -Map=opening-elf/$*.map -o opening-elf/$*.elf $<
	$(N64_DSO) -o opening-root/opening -c 2 opening-elf/$*.elf
