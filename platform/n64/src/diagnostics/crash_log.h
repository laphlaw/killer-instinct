#pragma once
#include <stdbool.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <backtrace.h>
#include <exception.h>
#include <libdragon.h>
#include "crash_context.h"

/* SummerCart RAM page below its USB staging area and above the playable ROM. */
enum { KI_CRASH_CART_ADDRESS = 0x13fec000, KI_CRASH_CART_BYTES = 4096 };

static bool ki_crash_cart_ready, ki_crash_capturing;
static unsigned ki_crash_length;
static uint32_t ki_crash_partial;

/* Keep the rolling history in a separate cartridge page so the original
 * stack trace still has its full capacity. */
enum {
    KI_CRASH_HISTORY_ADDRESS = KI_CRASH_CART_ADDRESS + KI_CRASH_CART_BYTES,
    KI_CRASH_HISTORY_MAGIC = 0x4b494831, /* KIH1 */
    KI_CRASH_HISTORY_SLOTS = 32,
};

enum KiCrashCheckpoint {
    KI_CRASH_BOOT = 1,
    KI_CRASH_BEFORE_UI_RELEASE,
    KI_CRASH_AFTER_UI_RELEASE,
    KI_CRASH_BEFORE_AUDIO_LOAD,
    KI_CRASH_AFTER_AUDIO_LOAD,
    KI_CRASH_ARENA_OPEN,
    KI_CRASH_ARENA_READY,
    KI_CRASH_MEMALIGN_FAILED,
};

typedef struct {
    uint32_t arena, from_phase, to_phase, mode, bout, tick, p1, p2;
} KiCrashMatch;

typedef struct {
    uint32_t sequence, checkpoint;
    KiCrashMatch match;
    uint32_t heap_free, heap_fragmented, heap_used;
    uint32_t phase_bank_bytes, audio_load, detail, alignment;
    char path[48];
} KiCrashHistoryRecord;

_Static_assert(sizeof(KiCrashHistoryRecord) == 116, "Crash history wire format");
_Static_assert(4 + KI_CRASH_HISTORY_SLOTS * sizeof(KiCrashHistoryRecord) <= KI_CRASH_CART_BYTES,
               "Crash history must fit its cartridge page");

static uint32_t ki_crash_history_sequence;
static KiCrashMatch ki_crash_match;
static const char *ki_crash_arena_path;
static unsigned ki_crash_bank_bytes;
static bool ki_crash_audio_load;

#include "crash_rsp_overlays.h"

enum {
    KI_CRASH_STACK_ADDRESS = KI_CRASH_HISTORY_ADDRESS + 3840,
    KI_CRASH_STACK_MAGIC = 0x4b495333, /* KIS3, with optional RSP page */
    KI_CRASH_STACK_FRAMES = 32,
};

typedef struct {
    uint32_t magic, kind, pc, count;
    KiCrashMatch match;
    char expression[64];
    uint32_t frames[KI_CRASH_STACK_FRAMES];
} KiCrashStack;

_Static_assert(sizeof(KiCrashStack) == 240, "Crash stack wire format");
_Static_assert(4 + KI_CRASH_HISTORY_SLOTS * sizeof(KiCrashHistoryRecord) <= 3840 &&
                   3840 + sizeof(KiCrashStack) <= KI_CRASH_CART_BYTES,
               "Crash stack must fit its cartridge page");

static bool ki_crash_stack_saved;
static exception_handler_t ki_crash_previous_exception;

enum {
    KI_CRASH_CONTEXT_ADDRESS = KI_CRASH_HISTORY_ADDRESS + KI_CRASH_CART_BYTES,
    KI_CRASH_CONTEXT_MAGIC = 0x4b495631, /* KIV1 */
    KI_CRASH_TICKS = 120,
};

static KiN64CrashVm ki_crash_vm;
static KiN64CrashTick ki_crash_ticks[KI_CRASH_TICKS];
static unsigned ki_crash_tick_next, ki_crash_tick_count;

_Static_assert(3 * sizeof(uint32_t) + sizeof(KiN64CrashVm) + sizeof ki_crash_ticks <=
                   KI_CRASH_CART_BYTES,
               "Crash context must fit its cartridge page");

void ki_n64_crash_vm(KiN64CrashVm vm) {
    if (!ki_crash_vm.opcode) {
        ki_crash_vm = vm;
    }
}

void ki_n64_crash_tick(const KiN64CrashTick *tick) {
    if (!ki_crash_cart_ready) {
        return;
    }
    ki_crash_vm.opcode = 0;
    ki_crash_ticks[ki_crash_tick_next] = *tick;
    if (++ki_crash_tick_next == KI_CRASH_TICKS) {
        ki_crash_tick_next = 0;
    }
    if (ki_crash_tick_count < KI_CRASH_TICKS) {
        ++ki_crash_tick_count;
    }
}

static void ki_crash_save_context(void) {
    const uint32_t page = KI_CRASH_CONTEXT_ADDRESS;
    io_write(page, 0);
    io_write(page + 4, ki_crash_tick_count);
    io_write(page + 8, ki_crash_vm.opcode != 0);
    uint32_t address = page + 12;
    if (ki_crash_vm.opcode) {
        const uint8_t *source = (const uint8_t *)&ki_crash_vm;
        for (unsigned i = 0; i < sizeof ki_crash_vm; i += 4, address += 4) {
            uint32_t word;
            memcpy(&word, source + i, sizeof word);
            io_write(address, word);
        }
    } else {
        address += sizeof ki_crash_vm;
    }
    unsigned slot = ki_crash_tick_count == KI_CRASH_TICKS ? ki_crash_tick_next : 0;
    for (unsigned n = 0; n < ki_crash_tick_count; ++n) {
        const uint8_t *source = (const uint8_t *)&ki_crash_ticks[slot];
        for (unsigned i = 0; i < sizeof(KiN64CrashTick); i += 4, address += 4) {
            uint32_t word;
            memcpy(&word, source + i, sizeof word);
            io_write(address, word);
        }
        if (++slot == KI_CRASH_TICKS) {
            slot = 0;
        }
    }
    io_write(page, KI_CRASH_CONTEXT_MAGIC);
}

static void ki_crash_save_stack(unsigned kind, uint32_t pc, const char *expression) {
    if (!ki_crash_cart_ready || ki_crash_stack_saved) {
        return;
    }
    ki_crash_stack_saved = true;
    KiCrashStack record = {.kind = kind, .pc = pc, .match = ki_crash_match};
    if (expression) {
        for (unsigned i = 0; i < sizeof record.expression - 1 && expression[i]; ++i) {
            record.expression[i] = expression[i];
        }
    }
    const uint8_t *source = (const uint8_t *)&record;
    io_write(KI_CRASH_STACK_ADDRESS, 0);
    for (unsigned i = 4; i < offsetof(KiCrashStack, frames); i += 4) {
        uint32_t word;
        memcpy(&word, source + i, sizeof word);
        io_write(KI_CRASH_STACK_ADDRESS + i, word);
    }
    /* Publish the cause before walking the stack in case unwinding faults. */
    io_write(KI_CRASH_STACK_ADDRESS, KI_CRASH_STACK_MAGIC);
    ki_crash_save_rsp_overlays();
    ki_crash_save_context();
    void *frames[KI_CRASH_STACK_FRAMES];
    const int count = backtrace(frames, KI_CRASH_STACK_FRAMES);
    for (int i = 0; i < count; ++i) {
        io_write(KI_CRASH_STACK_ADDRESS + offsetof(KiCrashStack, frames) + 4 * i,
                 (uintptr_t)frames[i]);
    }
    if (count > 0) {
        io_write(KI_CRASH_STACK_ADDRESS + offsetof(KiCrashStack, count), count);
    }
}

void __real___inspector_assertion(const char *, const char *, va_list) __attribute__((noreturn));

void __wrap___inspector_assertion(const char *expression, const char *message, va_list args) {
    ki_crash_save_stack(1, 0, expression);
    __real___inspector_assertion(expression, message, args);
}

static void ki_crash_exception(exception_t *exception) {
    ki_crash_save_stack(2, exception->regs->epc, NULL);
    ki_crash_previous_exception(exception);
}

static void ki_crash_history(enum KiCrashCheckpoint checkpoint, unsigned detail,
                             unsigned alignment) {
    if (!ki_crash_cart_ready || ki_crash_capturing) {
        return;
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    KiCrashHistoryRecord record = {
        .sequence = ++ki_crash_history_sequence,
        .checkpoint = checkpoint,
        .match = ki_crash_match,
        .heap_free = heap.free,
        .heap_fragmented = heap.fragmented,
        .heap_used = heap.used,
        .phase_bank_bytes = ki_crash_bank_bytes,
        .audio_load = ki_crash_audio_load,
        .detail = detail,
        .alignment = alignment,
    };
    if (ki_crash_arena_path) {
        for (unsigned i = 0; i < sizeof record.path - 1 && ki_crash_arena_path[i]; ++i) {
            record.path[i] = ki_crash_arena_path[i];
        }
    }
    const unsigned slot = (record.sequence - 1) % KI_CRASH_HISTORY_SLOTS;
    const uint32_t address = KI_CRASH_HISTORY_ADDRESS + 4 + slot * sizeof record;
    const uint8_t *source = (const uint8_t *)&record;
    /* Publish the sequence last so a USB read during a write can skip the slot. */
    io_write(address, 0);
    for (unsigned i = 4; i < sizeof record; i += 4) {
        uint32_t word;
        memcpy(&word, source + i, sizeof word);
        io_write(address + i, word);
    }
    io_write(address, record.sequence);
}

static void ki_crash_match_begin(KiCrashMatch match) {
    ki_crash_match = match;
    ki_crash_tick_next = ki_crash_tick_count = 0;
    ki_crash_vm.opcode = 0;
    ki_crash_arena_path = NULL;
    ki_crash_bank_bytes = 0;
    ki_crash_audio_load = false;
    ki_crash_history(KI_CRASH_BEFORE_UI_RELEASE, 0, 0);
}

static void ki_crash_stage_open(const char *path, unsigned arena, unsigned capacity,
                                bool audio_load) {
    ki_crash_match.arena = arena;
    ki_crash_arena_path = path;
    ki_crash_bank_bytes = capacity;
    ki_crash_audio_load = audio_load;
    ki_crash_history(KI_CRASH_ARENA_OPEN, 0, 0);
}

static void ki_crash_stage_ready(unsigned decoded_bytes) {
    ki_crash_history(KI_CRASH_ARENA_READY, decoded_bytes, 0);
    ki_crash_arena_path = NULL;
}

void *__real_memalign(size_t alignment, size_t size);

void *__wrap_memalign(size_t alignment, size_t size) {
    void *result = __real_memalign(alignment, size);
    if (!result && ki_crash_arena_path) {
        ki_crash_history(KI_CRASH_MEMALIGN_FAILED, size, alignment);
    }
    return result;
}

static void ki_crash_log_init(void) {
    if (io_read(0x1fff000c) != 0x53437632) {
        return;
    }
    io_write(0x1fff0004, 1);
    io_write(0x1fff0008, 1);
    io_write(0x1fff0000, 'C');
    for (unsigned i = 0; i < 1024; ++i) {
        unsigned status = io_read(0x1fff0000);
        if (status & 0x80000000u) {
            continue;
        }
        ki_crash_cart_ready = !(status & 0x40000000u);
        break;
    }
    if (ki_crash_cart_ready) {
        io_write(KI_CRASH_CART_ADDRESS, 0);
        io_write(KI_CRASH_RSP_ADDRESS, 0);
        io_write(KI_CRASH_HISTORY_ADDRESS, 0);
        for (unsigned i = 0; i < KI_CRASH_HISTORY_SLOTS; ++i) {
            io_write(KI_CRASH_HISTORY_ADDRESS + 4 + i * sizeof(KiCrashHistoryRecord), 0);
        }
        io_write(KI_CRASH_HISTORY_ADDRESS, KI_CRASH_HISTORY_MAGIC);
        ki_crash_history(KI_CRASH_BOOT, 0, 0);
        ki_crash_previous_exception = register_exception_handler(ki_crash_exception);
    }
}

static bool ki_crash_log_contains(const char *text, unsigned size, const char *keyword,
                                  unsigned length) {
    if (size < length) {
        return false;
    }
    for (unsigned i = 0; i <= size - length; ++i) {
        if (!memcmp(text + i, keyword, length)) {
            return true;
        }
    }
    return false;
}

static bool ki_crash_log_text(const void *data, unsigned size) {
    if (!ki_crash_cart_ready) {
        return false;
    }
    const char *text = data;
    if (!ki_crash_capturing) {
        if (!ki_crash_log_contains(text, size, "ASSERTION FAILED", 16) &&
            !ki_crash_log_contains(text, size, "CPU EXCEPTION", 13)) {
            return false;
        }
        ki_crash_capturing = true;
    }
    /* Keep the inspector independent of a connected USB log reader once a
     * crash starts. Each call publishes its text before returning. */
    for (unsigned i = 0; i < size && ki_crash_length < KI_CRASH_CART_BYTES - 8;
         ++i, ++ki_crash_length) {
        unsigned offset = ki_crash_length & 3;
        if (!offset) {
            ki_crash_partial = 0;
        }
        ki_crash_partial |= (uint32_t)(uint8_t)text[i] << (24 - 8 * offset);
        if (offset == 3) {
            io_write(KI_CRASH_CART_ADDRESS + 8 + (ki_crash_length & ~3u), ki_crash_partial);
        }
    }
    if (ki_crash_length & 3) {
        io_write(KI_CRASH_CART_ADDRESS + 8 + (ki_crash_length & ~3u), ki_crash_partial);
    }
    io_write(KI_CRASH_CART_ADDRESS + 4, ki_crash_length);
    io_write(KI_CRASH_CART_ADDRESS, 0x4b494352); /* KICR */
    return true;
}
