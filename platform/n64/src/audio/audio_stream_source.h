#pragma once
#include <cstddef>
#include <cstdint>
#include <climits>

/* One platform-owned stream for the seven paged original ROMs. The byte cache
 * and shared decoder retain their existing ownership and error contracts. */
struct KiAudioStreamSource {
    using Open = int (*)(void *, unsigned);
    using Read = bool (*)(void *, int, uint32_t, uint8_t *, size_t);
    using Close = void (*)(void *, int);
    static constexpr uint32_t ROM_BYTES = 0x80000;
    Open open_source = nullptr;
    Read read_source = nullptr;
    Close close_source = nullptr;
    void *context = nullptr;
    int handle = -1;
    unsigned chip = UINT_MAX;

    void close() {
        int old = handle;
        handle = -1;
        chip = UINT_MAX;
        if (old >= 0 && close_source) {
            close_source(context, old);
        }
    }

    void reset(Open open_fn, Read read_fn, Close close_fn, void *owner) {
        this->close();
        open_source = open_fn;
        read_source = read_fn;
        close_source = close_fn;
        context = owner;
    }

    bool read(unsigned next, uint32_t offset, uint8_t *out, size_t bytes) {
        if (!open_source || !read_source || !close_source || next < 1 || next > 7 ||
            offset > ROM_BYTES || bytes > ROM_BYTES - offset || (!out && bytes)) {
            return false;
        }
        if (!bytes) {
            return true;
        }
        if (handle < 0 || chip != next) {
            close();
            int opened = open_source(context, next);
            if (opened < 0) {
                return false;
            }
            handle = opened;
            chip = next;
        }
        if (read_source(context, handle, offset, out, bytes)) {
            return true;
        }
        close();
        return false;
    }
};
