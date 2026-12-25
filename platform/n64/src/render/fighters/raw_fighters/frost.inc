/* Glacius's type-22 ambient sprite comes from the fighter body bank.
 * Keep it out of the fighter-body LRU while the wisps overlap. */
unsigned ki_n64_glacius_frost = KI_N64_FROST_ORIGINAL;

enum { FROST_FRAMES = 25, FROST_WIDTH = 85 };

/* Keep the original row positions, drop the faintest blue and average up to four
 * neighboring intensities within a span. The mapped painter can then blend adjacent
 * framebuffer pixels in pairs. Never join spans across a transparent gap. */
static unsigned filter_frost_frame(const uint8_t *raw, uint8_t *out, unsigned capacity) {
    unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    if (width > FROST_WIDTH || capacity < 8) {
        return 0;
    }
    memcpy(out, raw, 8);
    unsigned used = 8;
    const uint8_t *row = raw + 8;
    for (unsigned y = 0; y < height; ++y) {
        if (used == capacity) {
            return 0;
        }
        unsigned start = used++, x = 0;
        uint8_t intensities[FROST_WIDTH] = {0};
        const uint8_t *packet = row + 1;
        row += *row;
        while (packet < row) {
            x += *packet++;
            while (packet < row) {
                unsigned code = *packet++;
                if (!code) {
                    break;
                }
                unsigned length = (code & 7) + 1;
                if (x + length > width) {
                    return 0;
                }
                memset(intensities + x, code >> 3, length);
                x += length;
            }
        }

        unsigned previous = 0;
        for (x = 0; x < width;) {
            while (x < width && intensities[x] < 3) {
                ++x;
            }
            if (x == width) {
                break;
            }
            if (used == capacity) {
                return 0;
            }
            out[used++] = x - previous;
            while (x < width && intensities[x] >= 3) {
                unsigned count = 0, sum = 0;
                while (count < 4 && x < width && intensities[x] >= 3) {
                    sum += intensities[x++];
                    ++count;
                }
                if (capacity - used < 2) {
                    return 0;
                }
                out[used++] = ((sum + count / 2) / count) * 8 + count - 1;
            }
            out[used++] = 0;
            previous = x;
        }
        out[start] = used - start;
    }
    return used;
}

static const uint8_t *frost_frame(const KiFighterGroup *group, unsigned frame) {
    static uint16_t filtered_offsets[FROST_FRAMES];
    static unsigned used;
    const unsigned prefix = KI_EFFECT_FRAME_LINES * KI_EFFECT_FRAME_BYTES;
    if (group != &ki_fighter_groups[KI_CHARACTER_GLACIUS][2] || group->frames != FROST_FRAMES ||
        !frame || frame > FROST_FRAMES || effect_group_capacity < prefix + group->bytes) {
        return NULL;
    }
    GroupSlot *slot = &effect_slots[0];
    uint8_t *source = slot->data + prefix;
    if (!frost_resident) {
        if (slot->group && slot->group->bytes > prefix) {
            slot->group = NULL;
        }
        ki_thunder_glow_cached_pose = NULL;
        if (!read_fighter_effect(&body_bank, group->offset, source, group->bytes)) {
            ki_n64_fatal("Frost group unavailable");
        }
        memset(filtered_offsets, 0, sizeof filtered_offsets);
        used = 1;
        frost_resident = true;
    }

    const uint8_t *raw = source + frame_offset(source, frame, FROST_FRAMES);
    if (ki_n64_glacius_frost != KI_N64_FROST_FILTERED) {
        return raw;
    }
    uint8_t *filtered = source + group->bytes;
    unsigned room = effect_group_capacity - prefix - group->bytes;
    uint16_t *offset = &filtered_offsets[frame - 1];
    if (!*offset) {
        const unsigned bytes = used < room && used < UINT16_MAX
                                   ? filter_frost_frame(raw, filtered + used, room - used)
                                   : 0;
        *offset = bytes ? used : UINT16_MAX;
        used += bytes;
    }
    return *offset == UINT16_MAX ? raw : filtered + *offset;
}
