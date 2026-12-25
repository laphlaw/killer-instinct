#pragma once
#include "DCSDecoderNative.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#ifdef N64
#include <libdragon.h>
#define LOG debugf
#else
#define LOG std::printf
#endif
struct Access : DCSDecoderNative {
  public:
    using Bit = ROMBitPointer;
    using Info = ROMInfo;
};

struct Trace {
    uint32_t offset;
    unsigned bytes;
};

struct Context {
    uint32_t before = 0x11223344;
    uint8_t data[64] = {};
    uint32_t after = 0x55667788;
    Trace trace[16] = {};
    unsigned calls = 0, fail_at = 0, no_reads = 0;

    static bool Read(void *opaque, uint32_t offset, uint8_t *out, size_t bytes) {
        auto &c = *static_cast<Context *>(opaque);
        assert(c.calls < 16);
        c.trace[c.calls++] = {offset, static_cast<unsigned>(bytes)};
        if (c.calls == c.fail_at) {
            return false;
        }
        assert(offset <= sizeof(c.data) && bytes <= sizeof(c.data) - offset);
        std::memcpy(out, c.data + offset, bytes);
        return true;
    }

    void Reset() {
        calls = no_reads = 0;
        std::memset(trace, 0, sizeof(trace));
    }
};

struct Result {
    uint32_t before[4];
    uint16_t band[32];
    uint32_t after[4];
    bool stop, valid;
    unsigned written;
};

extern "C" void ki_huff_old(Access::Bit &, const uint16_t *, int, int, int, Result &, Context &);
extern "C" void ki_huff_new(Access::Bit &, const uint16_t *, int, int, int, Result &, Context &);
