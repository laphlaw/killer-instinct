/* Source boundaries plus optional original helper pre/post RAM pair:
 * test-objects pre.bin post.bin slotHex nearestHex secondHex markerHex radiusHex
 * The original pair must be exactly8MiB and have no persistent writes. */
#include "core/ai/cpu_ai_objects.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned index, width;
    uint8_t offset;
} Read;

typedef struct {
    KiCpuAiVmRecord record;
    uint8_t size, raw[32][256];
    KiCpuAiObjectsContext context;
    Read reads[400];
    unsigned count, fail_at, self_reads;
    bool byte_upper_bits, mutate_inputs, dynamic_self;
} Fixture;

static void put_word(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[i] = (uint8_t)(value >> (i * 8u));
    }
}

static uint32_t word(const uint8_t *bytes, unsigned width) {
    uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i) {
        value |= (uint32_t)bytes[i] << (i * 8u);
    }
    return value;
}

static bool field(void *opaque, unsigned index, uint8_t offset, unsigned width, uint32_t *value) {
    Fixture *f = opaque;
    assert(index < 32 && (width == 1 || width == 4));
    if (index < 2) {
        assert(width == 4 && (offset == 4 || offset == 8 || offset == 0x68));
    } else {
        assert((width == 1 && (offset == 0 || offset == 0x24 || offset == 0x54 || offset == 0x61 ||
                               offset == 0x8a)) ||
               (width == 4 && (offset == 4 || offset == 8 || offset == 0x68)));
    }
    assert(f->count < 400);
    f->reads[f->count++] = (Read){index, width, offset};
    if (f->mutate_inputs && f->count == 1) {
        f->size = 0;
        f->record.bytes[0x0e] = 0;
    }
    if (f->count == f->fail_at) {
        return false;
    }
    *value = word(f->raw[index] + offset, width);
    if (width == 1 && f->byte_upper_bits) {
        *value |= 0xa5b60000u;
    }
    if (f->dynamic_self && index == f->context.self_slot && offset == 4) {
        *value = f->self_reads++ * 256u;
    }
    return true;
}

static void initialize(Fixture *f, unsigned slot) {
    memset(f, 0, sizeof(*f));
    f->size = 20;
    f->record.bytes[0x0e] = 80;
    f->context = (KiCpuAiObjectsContext){&f->record, &f->size, slot, field, f};
}

static void candidate(Fixture *f, unsigned index, uint32_t x, uint32_t y) {
    f->raw[index][0] = 0x12;
    f->raw[index][0x61] = 1;
    f->raw[index][0x54] = (uint8_t)(1u - f->context.self_slot);
    put_word(f->raw[index] + 4, x);
    put_word(f->raw[index] + 8, y);
}

static KiCpuAiObjectsResult scan(Fixture *f) {
    uint8_t before[32][256];
    memcpy(before, f->raw, sizeof(before));
    KiCpuAiVmRecord record = f->record;
    uint8_t size = f->size;
    KiCpuAiObjectsResult r = ki_cpu_ai_objects_scan(&f->context);
    assert(!memcmp(before, f->raw, sizeof(before)) &&
           !memcmp(&record, &f->record, sizeof(record)) && size == f->size);
    return r;
}

static void metrics(KiCpuAiObjectsResult r, uint32_t nearest, uint32_t second, uint8_t marker,
                    uint32_t radius) {
    assert(r.status == KI_CPU_AI_OBJECTS_OK && r.source_address == 0x8800ff74u && !r.read_address);
    assert(r.nearest == nearest && r.second == second && r.marker == marker &&
           r.radius_squared == radius);
}

static void trace(const Fixture *f, unsigned at, unsigned index, uint8_t offset, unsigned width) {
    assert(at < f->count && f->reads[at].index == index && f->reads[at].offset == offset &&
           f->reads[at].width == width);
}

static void full_candidate_trace(const Fixture *f, unsigned at, unsigned index) {
    const uint8_t offsets[] = {0, 0x61, 0x54, 0x68, 0x68, 0x24, 0x8a, 4, 4, 8, 8};
    const unsigned widths[] = {1, 1, 1, 4, 4, 1, 1, 4, 4, 4, 4};
    for (unsigned i = 0; i < 11; ++i) {
        trace(f, at + i, i == 4 || i == 8 || i == 10 ? f->context.self_slot : index, offsets[i],
              widths[i]);
    }
}

/* FE68 through the FF78 delay slot. The three kind-20 objects stay
 * present in each v1.5d sample. Vary the last slot after 29 iterations. */
static void scan_cycles(void) {
    static const unsigned expected[] = {240, 244, 246, 249, 256, 285, 286, 285};
    for (unsigned slot = 0; slot < 2; slot++) {
        for (unsigned n = 0; n < 8; n++) {
            Fixture f;
            initialize(&f, slot);
            for (unsigned i = 6; i <= 8; i++) {
                candidate(&f, i, 0, 0);
                f.raw[i][0x61] = 20;
            }
            if (n) {
                candidate(&f, 31, n == 7 ? 0x1000000u : 0, 0);
            }
            f.raw[31][0x61] = n == 1 ? 20 : n == 2 ? 21 : 22;
            if (n == 3) {
                f.raw[31][0x54] = slot;
            }
            f.raw[31][0x24] = n == 4 ? 0xfe : 2;
            f.raw[31][0x8a] = n == 6 ? 12 : 0;
            KiCpuAiCycles cycles = {0};
            ki_cpu_ai_cycles_begin(&cycles, 0x8800fe68u);
            KiCpuAiObjectsResult result =
                ki_cpu_ai_objects_scan_with_cycles(&f.context, &cycles, 0x8800f1f8u);
            ki_cpu_ai_cycles_finish(&cycles, 0x8800f1f8u);
            assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE &&
                   cycles.elapsed_cycles == expected[n]);
            metrics(result, n < 5 ? KI_CPU_AI_OBJECT_SENTINEL : 0, KI_CPU_AI_OBJECT_SENTINEL,
                    n == 6 ? 12 : 0, 10000);
        }
    }
}

static void traversal_and_guards(void) {
    Fixture f;
    for (unsigned slot = 0; slot < 2; ++slot) {
        initialize(&f, slot);
        f.byte_upper_bits = true;
        metrics(scan(&f), KI_CPU_AI_OBJECT_SENTINEL, KI_CPU_AI_OBJECT_SENTINEL, 0, 10000);
        assert(f.count == 30);
        for (unsigned i = 0; i < 30; ++i) {
            trace(&f, i, i + 2u, 0, 1);
        }
        initialize(&f, slot);
        candidate(&f, 31, 3u * 256u, 0);
        metrics(scan(&f), 9, KI_CPU_AI_OBJECT_SENTINEL, 0, 10000);
        assert(f.count == 40);
        full_candidate_trace(&f, 29, 31);
        for (unsigned reject = 0; reject < 4; ++reject) {
            initialize(&f, slot);
            candidate(&f, 2, 0, 0);
            f.raw[2][0x8a] = 0x0c;
            if (reject < 2) {
                f.raw[2][0x61] = (uint8_t)(0x14u + reject);
            } else if (reject == 2) {
                f.raw[2][0x54] = (uint8_t)slot;
            } else {
                f.raw[2][0x24] = 0x80; /*Zero projected delta with negative LB rejects.*/
            }
            metrics(scan(&f), KI_CPU_AI_OBJECT_SENTINEL, KI_CPU_AI_OBJECT_SENTINEL, 0, 10000);
            assert(f.count == (reject < 2 ? 31u : reject == 2 ? 32u : 35u));
            assert(f.reads[f.count - 1u].index == 31);
        }
    }
    initialize(&f, 0);
    candidate(&f, 2, 3u * 256u, 0);
    f.byte_upper_bits = true;
    f.raw[2][0x8a] = 12;
    metrics(scan(&f), 9, KI_CPU_AI_OBJECT_SENTINEL, 12, 10000);
    full_candidate_trace(&f, 0, 2); /*Every byte load discards callback upper bits.*/
    initialize(&f, 0);
    candidate(&f, 2, 0, 0);
    put_word(f.raw[0] + 0x68, 0x7fffffffu);
    put_word(f.raw[2] + 0x68, 0x80000000u);
    f.raw[2][0x24] = 0xff;
    metrics(scan(&f), 0, KI_CPU_AI_OBJECT_SENTINEL, 0, 10000); /*Wrapped negative XOR signedLB.*/
    initialize(&f, 0);
    candidate(&f, 2, 0, 0);
    put_word(f.raw[2] + 0x68, 1);
    metrics(scan(&f), KI_CPU_AI_OBJECT_SENTINEL, KI_CPU_AI_OBJECT_SENTINEL, 0, 10000);
}

static void ranking_and_arithmetic(void) {
    Fixture f;
    initialize(&f, 0);
    candidate(&f, 2, 5u * 256u, 0);
    candidate(&f, 3, 6u * 256u, 0);
    candidate(&f, 4, 4u * 256u, 0);
    candidate(&f, 5, 5u * 256u, 0);
    metrics(scan(&f), 16, 25, 0, 10000);
    initialize(&f, 0);
    candidate(&f, 2, 5u * 256u, 0);
    candidate(&f, 3, 5u * 256u, 0);
    metrics(scan(&f), 25, 25, 0, 10000); /*Ties enter nearest, old nearest becomes second.*/
    initialize(&f, 0);
    candidate(&f, 2, 16385u * 256u, 0);
    f.raw[2][0x8a] = 12;
    metrics(scan(&f), KI_CPU_AI_OBJECT_SENTINEL, KI_CPU_AI_OBJECT_SENTINEL, 12, 10000);
    initialize(&f, 0);
    candidate(&f, 2, 16384u * 256u, 0);
    f.raw[2][0x8a] = 12;
    metrics(scan(&f), KI_CPU_AI_OBJECT_SENTINEL, KI_CPU_AI_OBJECT_SENTINEL, 12,
            10000); /*Exact sentinel collision.*/
    initialize(&f, 0);
    candidate(&f, 2, 16385u * 256u, 0);
    f.raw[2][0x8a] = 12;
    candidate(&f, 3, 1u * 256u, 0);
    metrics(scan(&f), 1, KI_CPU_AI_OBJECT_SENTINEL, 12, 10000);
    initialize(&f, 0);
    candidate(&f, 2, 46341u * 256u, 0);
    candidate(&f, 3, 1u * 256u, 0);
    metrics(scan(&f), 0x80001219u, 1, 0, 10000); /*Signed low32 ranks wrapped negative first.*/
    initialize(&f, 0);
    candidate(&f, 2, 46341u * 256u, 46341u * 256u);
    metrics(scan(&f), 0x2432u, KI_CPU_AI_OBJECT_SENTINEL, 0, 10000); /*Both products/sum low32.*/
    initialize(&f, 0);
    candidate(&f, 2, 0x80000100u, 0);
    put_word(f.raw[0] + 4, 0x7fffffffu);
    metrics(scan(&f), 1, KI_CPU_AI_OBJECT_SENTINEL, 0, 10000); /*SUBU wraps beforeSRA.*/
    initialize(&f, 0);
    candidate(&f, 2, 0, 0);
    put_word(f.raw[0] + 4, 1);
    put_word(f.raw[0] + 8, 1);
    metrics(scan(&f), 2, KI_CPU_AI_OBJECT_SENTINEL, 0,
            10000); /*Negative fraction floors, not abs/truncation.*/
    initialize(&f, 0);
    candidate(&f, 2, 0x01000000u, 0);
    metrics(scan(&f), 0, KI_CPU_AI_OBJECT_SENTINEL, 0, 10000); /*q65536square low32zero.*/
    initialize(&f, 0);
    f.record.bytes[0x0e] = f.size = 255;
    metrics(scan(&f), KI_CPU_AI_OBJECT_SENTINEL, KI_CPU_AI_OBJECT_SENTINEL, 0, 260100);
    initialize(&f, 0);
    f.mutate_inputs = true;
    metrics(ki_cpu_ai_objects_scan(&f.context), KI_CPU_AI_OBJECT_SENTINEL,
            KI_CPU_AI_OBJECT_SENTINEL, 0, 10000);
    assert(!f.size &&
           !f.record.bytes[0x0e]); /*Callback experiment proves E/size captured BEFORE pool.*/
    initialize(&f, 0);
    candidate(&f, 2, 256, 0);
    candidate(&f, 3, 256, 0);
    f.dynamic_self = true;
    metrics(scan(&f), 0, 1, 0, 10000);
    assert(f.self_reads == 2);
    full_candidate_trace(&f, 0, 2);
    full_candidate_trace(&f, 11, 3);
}

static void missing_and_failures(void) {
    Fixture f;
    initialize(&f, 1);
    f.context.record = NULL;
    KiCpuAiObjectsResult r = scan(&f);
    assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_CONTEXT && r.source_address == 0x8800fe6cu &&
           r.read_address == 0x88089cf6u && !f.count && !r.nearest && !r.radius_squared);
    initialize(&f, 0);
    f.context.opponent_size = NULL;
    r = scan(&f);
    assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_CONTEXT && r.source_address == 0x8800fe70u &&
           r.read_address == 0x88088518u && !f.count && !r.radius_squared);
    initialize(&f, 0);
    f.context.read_field = NULL;
    r = scan(&f);
    assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_CONTEXT && r.source_address == 0x8800fea0u &&
           r.read_address == 0x8808be00u && !f.count && r.radius_squared == 10000);
    const uint32_t sources[] = {0x8800fea0u, 0x8800feb0u, 0x8800fec8u, 0x8800fed4u,
                                0x8800fed8u, 0x8800fee0u, 0x8800fef0u, 0x8800ff04u,
                                0x8800ff08u, 0x8800ff18u, 0x8800ff1cu};
    for (unsigned failed = 1; failed <= 11; ++failed) {
        initialize(&f, 1);
        candidate(&f, 2, 256, 256);
        f.raw[2][0x8a] = 12;
        f.fail_at = failed;
        r = scan(&f);
        Read last = f.reads[failed - 1u];
        assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ &&
               r.source_address == sources[failed - 1u]);
        assert(r.read_address == 0x8808bc00u + last.index * 256u + last.offset &&
               f.count == failed);
        assert(r.nearest == KI_CPU_AI_OBJECT_SENTINEL && r.second == KI_CPU_AI_OBJECT_SENTINEL &&
               r.radius_squared == 10000);
        assert(r.marker == (failed >= 8 ? 12 : 0)); /*Sticky marker precedes failing world reads.*/
    }
    initialize(&f, 0);
    candidate(&f, 2, 256, 0);
    f.raw[2][0x8a] = 12;
    f.fail_at = 12;
    r = scan(&f);
    assert(r.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ && r.read_address == 0x8808bf00u);
    assert(r.nearest == 1 && r.second == KI_CPU_AI_OBJECT_SENTINEL && r.marker == 12);
}

typedef struct {
    const uint8_t *bytes;
    unsigned count;
} RamView;

static bool ram_field(void *opaque, unsigned index, uint8_t offset, unsigned width,
                      uint32_t *value) {
    RamView *view = opaque;
    assert(index < 32 && (width == 1 || width == 4));
    *value = word(view->bytes + 0x8bc00u + index * 256u + offset, width);
    ++view->count;
    return true;
}

static uint8_t *read_ram(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file);
    uint8_t *bytes = malloc(0x800000u);
    assert(bytes);
    assert(fread(bytes, 1, 0x800000u, file) == 0x800000u);
    assert(fgetc(file) == EOF && !ferror(file) && !fclose(file));
    return bytes;
}

static uint32_t hex(const char *text) {
    uint32_t value;
    char extra;
    assert(sscanf(text, "%" SCNx32 "%c", &value, &extra) == 1);
    return value;
}

static void original_fixture(char **argv) {
    uint8_t *pre = read_ram(argv[1]), *post = read_ram(argv[2]);
    unsigned slot = hex(argv[3]);
    assert(slot < 2);
    uint32_t nearest = hex(argv[4]), second = hex(argv[5]), marker = hex(argv[6]),
             radius = hex(argv[7]);
    assert(marker < 256);
    RamView view = {pre, 0};
    KiCpuAiObjectsContext ctx = {
        .record = (const KiCpuAiVmRecord *)(const void *)(pre + 0x89cc8u + slot * 32u),
        .opponent_size = pre + 0x88518u,
        .self_slot = slot,
        .read_field = ram_field,
        .read_context = &view};
    KiCpuAiObjectsResult r = ki_cpu_ai_objects_scan(&ctx);
    metrics(r, nearest, second, (uint8_t)marker, radius);
    assert(!memcmp(pre, post, 0x800000u));
    printf("Original object helper: RAM8388608 unchanged; T3=%08" PRIx32 " T4=%08" PRIx32
           " T5=%02" PRIx8 " S4=%08" PRIx32 " S5_duplicate=%08" PRIx32 " loads=%u\n",
           r.nearest, r.second, r.marker, r.radius_squared, r.nearest, view.count);
    free(pre);
    free(post);
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 8);
    scan_cycles();
    traversal_and_guards();
    ranking_and_arithmetic();
    missing_and_failures();
    if (argc == 8) {
        original_fixture(argv);
    }
    puts("Object helper source boundaries passed; live pool/coordinate bridge unaccepted");
    return 0;
}
