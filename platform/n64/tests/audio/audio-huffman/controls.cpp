#include "fixture.h"
#include "tables.h"
static unsigned cases = 0, throws = 0, malformed = 0, resident = 0, reader = 0, consumes = 0,
                source_calls = 0;
static uint32_t fnv = 2166136261u;

static void hash(unsigned x) {
    for (unsigned i = 0; i < 4; ++i) {
        fnv = (fnv ^ (x & 255)) * 16777619u;
        x >>= 8;
    }
}

static bool state_equal(const Access::Bit &a, const Access::Bit &b) {
    return a.p.chipSelect == b.p.chipSelect && a.p.p == b.p.p && a.p.source == b.p.source &&
           a.p.offset == b.p.offset && a.buf == b.buf && a.nBits == b.nBits;
}

static void run(unsigned book, unsigned index, unsigned available, bool use_reader, unsigned offset,
                unsigned size, unsigned fail_at, int outputCount, bool require_throw = false) {
    auto &tab = books[book];
    Context ctx;
    ctx.fail_at = fail_at;
    const uint64_t suffix = UINT64_C(0x4a95b36cd0e78123);
    const uint64_t stream =
        (uint64_t(index) << (64 - tab.max)) | (suffix & ((UINT64_C(1) << (64 - tab.max)) - 1));
    for (unsigned i = 0; i < sizeof(ctx.data); ++i) {
        ctx.data[i] = uint8_t(i * 37 + 11);
    }
    for (unsigned i = 0; i < 3 && available + 8 * i <= 56 && offset + i < sizeof(ctx.data); ++i) {
        ctx.data[offset + i] = uint8_t(stream >> (56 - available - 8 * i));
    }
    Access::Info info;
    info.Set(3, use_reader ? nullptr : ctx.data, size);
    if (use_reader) {
        info.reader = Context::Read;
        info.readerContext = &ctx;
    }
    Access::Bit initial(DCSDecoder::ROMPointer(3, ctx.data + offset));
    if (use_reader) {
        initial.p = DCSDecoder::ROMPointer(3, &info, offset);
    }
    initial.nBits = int(available);
    uint32_t mask = available == 0 ? 0 : UINT32_MAX << (32 - available);
    initial.buf = uint32_t(stream >> 32) & mask;
    auto a = initial, b = initial;
    Result oa, ob;
    std::memset(&oa, 0xa5, sizeof(oa));
    oa.stop = false;
    oa.valid = true;
    oa.written = 0;
    std::memcpy(&ob, &oa, sizeof(oa));
    bool ea = false, eb = false;
    DCSDecoder::ROMReadError xa{}, xb{};
    try {
        ki_huff_old(a, tab.entries, int(tab.max), 1 << book, outputCount, oa, ctx);
    } catch (const DCSDecoder::ROMReadError &e) {
        ea = true;
        xa = e;
    }
    Context oldctx = ctx;
    ctx.Reset();
    try {
        ki_huff_new(b, tab.entries, int(tab.max), 1 << book, outputCount, ob, ctx);
    } catch (const DCSDecoder::ROMReadError &e) {
        eb = true;
        xb = e;
    }
    assert(ea == eb && (!require_throw || ea));
    if (ea) {
        assert(xa.chipSelect == xb.chipSelect && xa.offset == xb.offset && xa.bytes == xb.bytes);
    }
    assert(state_equal(a, b));
    assert(!std::memcmp(&oa, &ob, sizeof(oa)));
    assert(oldctx.calls == ctx.calls && oldctx.no_reads == ctx.no_reads &&
           !std::memcmp(oldctx.trace, ctx.trace, sizeof(ctx.trace)));
    assert(ctx.before == 0x11223344 && ctx.after == 0x55667788 &&
           !std::memcmp(ctx.data, oldctx.data, sizeof(ctx.data)));
    for (unsigned i = 0; i < 4; ++i) {
        assert(oa.before[i] == 0xa5a5a5a5 && oa.after[i] == 0xa5a5a5a5);
    }
    ++cases;
    if (ea) {
        ++throws;
    } else if (!oa.valid) {
        ++malformed;
    }
    if (use_reader) {
        ++reader;
    } else {
        ++resident;
    }
    consumes += ctx.no_reads;
    source_calls += ctx.calls;
    hash(book);
    hash(index);
    hash(available);
    hash(a.buf);
    hash(unsigned(a.nBits));
    hash(a.p.offset);
    hash(ctx.calls);
    hash(ctx.no_reads);
    hash(ea);
    hash(oa.stop);
    hash(oa.valid);
    hash(oa.written);
    for (unsigned i = 0; i < 32; ++i) {
        hash(oa.band[i]);
    }
}
#ifdef N64
int ki_pcm_check_main(int, char **);
#endif
int main(int argc, char **argv) {
#ifdef N64
    debug_init_isviewer();
#else
    (void)argc;
    (void)argv;
#endif
    unsigned entries = 0;
    for (unsigned book = 0; book < 6; ++book) {
        auto &t = books[book];
        for (unsigned index = 0; index < t.count; ++index) {
            ++entries;
            assert(t.entries[index] >> 8 >= 1 && t.entries[index] >> 8 <= t.max);
            const unsigned buffers[] = {0, t.max - 1, t.max, t.max + 1, 31, 32};
            for (unsigned available : buffers) {
                for (bool paged : {false, true}) {
                    run(book, index, available, paged, 7, 32, 0, 1);
                }
            }
            if (t.entries[index] & 0x80) {
                for (bool paged : {false, true}) {
                    run(book, index, t.max + 1, paged, 7, 32, 0, 2);
                }
            }
        }
        // Preserve necessary first-lookahead prefetch across page/EOF/failure.
        run(book, 0, 0, true, 32, 32, 0, 1, true);
        if (t.max >= 8) {
            run(book, 0, 0, true, 31, 32, 0, 1, true);
        }
        for (unsigned fail = 1; fail <= t.max / 8 + 1; ++fail) {
            run(book, 0, 0, true, 7, 32, fail, 1, true);
        }
        // Multiple ordinary symbols exercise completed writes before late read failures.
        run(book, 0, 0, true, 7, 32, 2, 3);
    }
    assert(entries == 940 && resident && reader && throws && malformed && consumes);
    LOG("HUFFMAN_CONTROLS passed=1 entries=%u cases=%u throws=%u malformed=%u resident=%u "
        "reader=%u consumes=%u source_calls=%u fnv=%08x\n",
        entries, cases, throws, malformed, resident, reader, consumes, source_calls,
        static_cast<unsigned>(fnv));
#ifdef N64
    return ki_pcm_check_main(argc, argv);
#else
    return 0;
#endif
}
