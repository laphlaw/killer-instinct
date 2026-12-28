extern "C" unsigned ki_audio_exact_flags;
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <new>
#ifndef KI_AUDIO_POLICY_ALLOC
#define KI_AUDIO_POLICY_ALLOC(n) ::aligned_alloc(16, (n))
#endif
/* Platform-owned original-ROM byte cache. Decoder pointers retain logical
 * offsets, never these evictable addresses. The reader must copy exact bytes. */
#ifndef KI_AUDIO_ROM_CACHE_SLOTS
#define KI_AUDIO_ROM_CACHE_SLOTS 32
#endif
struct KiAudioRomCache {
    static constexpr unsigned PAGE = 4096, ROM_BYTES = 0x80000;
#ifdef KI_N64_ALT_MUSIC
    // Leave four more pages of RDRAM for the VS-to-stage transition.
    static constexpr unsigned SLOTS = 60;
#else
    static constexpr unsigned SLOTS = 64;
#endif
    using Read = bool (*)(void *, unsigned, uint32_t, uint8_t *, size_t);
    Read source = nullptr;
    void *context = nullptr;

    struct Page {
        uint32_t tag = UINT32_MAX;
        alignas(16) uint8_t bytes[PAGE];
    } *pages = nullptr;

    unsigned active_slots = SLOTS;
    uint8_t last_used[SLOTS / 2] = {};

    ~KiAudioRomCache() {
        std::free(pages);
    }

    bool configure(unsigned n) {
        if (n != 1 && n != SLOTS) {
            return false;
        }
        if (pages && n == active_slots) {
            return true;
        }
        Page *p = static_cast<Page *>(KI_AUDIO_POLICY_ALLOC(n * sizeof(Page)));
        if (!p) {
            return false;
        }
        for (unsigned i = 0; i < n; ++i) {
            new (&p[i]) Page;
        }
        std::free(pages);
        pages = p;
        active_slots = n;
        hits = misses = bytes = errors = 0;
        return true;
    }

    uint32_t hits = 0, misses = 0, bytes = 0, errors = 0;

    void reset(Read read_fn, void *owner) {
        source = read_fn;
        context = owner;
        hits = misses = bytes = errors = 0;
        if (!pages) {
            bool ok = configure(active_slots);
            assert(ok);
        }
        for (unsigned i = 0; i < active_slots; ++i) {
            pages[i].tag = UINT32_MAX;
        }
    }

    // A page view is consumed synchronously, before another cache lookup.
    const uint8_t *borrow(unsigned chip, uint32_t offset) {
        if (!source || chip >= 8 || offset >= ROM_BYTES) {
            ++errors;
            return nullptr;
        }
        const unsigned page = offset / PAGE;
        const unsigned hash = page + chip * 33;
        const unsigned index = (ki_audio_exact_flags & 1) && (SLOTS & (SLOTS - 1)) == 0
                                   ? (hash & (active_slots - 1))
                                   : (hash % active_slots);
        const uint32_t tag = chip * (ROM_BYTES / PAGE) + page;
        // Keep two colliding streams resident without adding ROM page storage.
        unsigned slot = index;
        if (active_slots == SLOTS) {
            const unsigned first = index & ~1u;
            if (pages[first].tag == tag) {
                slot = first;
            } else if (pages[first + 1].tag == tag) {
                slot = first + 1;
            } else if (pages[first].tag == UINT32_MAX) {
                slot = first;
            } else if (pages[first + 1].tag == UINT32_MAX) {
                slot = first + 1;
            } else {
                slot = first + (last_used[first / 2] ^ 1u);
            }
        }
        auto &p = pages[slot];
        if (p.tag != tag) {
            if (!source(context, chip, page * PAGE, p.bytes, PAGE)) {
                p.tag = UINT32_MAX;
                ++errors;
                return nullptr;
            }
            p.tag = tag;
            ++misses;
            bytes += PAGE;
        } else {
            ++hits;
        }
        if (active_slots == SLOTS) {
            last_used[slot / 2] = slot & 1;
        }
        return p.bytes + offset % PAGE;
    }

    bool read(unsigned chip, uint32_t offset, uint8_t *out, size_t length) {
        if (!source || chip >= 8 || offset > ROM_BYTES || length > ROM_BYTES - offset ||
            (!out && length)) {
            ++errors;
            return false;
        }
        while (length) {
            const auto *data = borrow(chip, offset);
            if (!data) {
                return false;
            }
            size_t count = PAGE - offset % PAGE;
            if (count > length) {
                count = length;
            }
            std::memcpy(out, data, count);
            out += count;
            offset += count;
            length -= count;
        }
        return true;
    }
};
