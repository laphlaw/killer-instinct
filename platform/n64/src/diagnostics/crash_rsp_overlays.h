#pragma once

#include <rspq_constants.h>
#include "rsp_overlay_slots.h"

enum {
    KI_CRASH_RSP_ADDRESS = KI_CRASH_CART_ADDRESS - KI_CRASH_CART_BYTES,
    KI_CRASH_RSP_MAGIC = 0x4b495231, /* KIR1 */
    KI_CRASH_RSP_EVENTS = 64,
    KI_CRASH_RSP_NAME = 28,
};

enum KiCrashRspOperation {
    KI_RSP_REGISTERING = 1,
    KI_RSP_REGISTERED,
    KI_RSP_RELEASING,
    KI_RSP_RELEASED,
    KI_RSP_CLOSED,
};

typedef struct {
    uint32_t operation, slot, span, arena, bout, tick, caller;
    char name[KI_CRASH_RSP_NAME];
} KiCrashRspEvent;

typedef struct {
    const char *name;
    uint32_t span;
} KiCrashRspOwner;

static KiCrashRspOwner ki_crash_rsp_owners[RSPQ_MAX_OVERLAYS];
static KiCrashRspEvent ki_crash_rsp_events[KI_CRASH_RSP_EVENTS];
static unsigned ki_crash_rsp_next, ki_crash_rsp_count;
static const unsigned *ki_crash_rsp_session_tick;

bool ki_n64_rsp_overlay_slot_available(void) {
    unsigned slot = 1;
    while (slot < RSPQ_MAX_OVERLAYS) {
        const unsigned span = ki_crash_rsp_owners[slot].span;
        if (!span) {
            return true;
        }
        slot += span;
    }
    return false;
}

_Static_assert(RSPQ_MAX_OVERLAYS == 16 && sizeof(KiCrashRspEvent) == 56 &&
                   8 + (RSPQ_MAX_OVERLAYS - 1) * (4 + KI_CRASH_RSP_NAME) +
                           sizeof ki_crash_rsp_events <=
                       KI_CRASH_CART_BYTES,
               "RSP overlay diagnostics must fit their cartridge page");

/* Libdragon places the terminated command descriptors after its common DMEM
 * image and overlay header. One overlay ID covers 16 descriptors. */
extern const uint8_t rsp_queue_data_start[], rsp_queue_data_end[];

static unsigned ki_crash_rsp_span(const rsp_ucode_t *ucode) {
    if (!ucode) {
        return 0;
    }
    const uintptr_t offset =
        (uintptr_t)rsp_queue_data_end - (uintptr_t)rsp_queue_data_start + RSPQ_OVERLAY_HEADER_SIZE;
    const uintptr_t bytes = (uintptr_t)ucode->data_end - (uintptr_t)ucode->data;
    if (bytes < offset) {
        return 0;
    }
    const uint16_t *commands = (const uint16_t *)(ucode->data + offset);
    const unsigned available = (bytes - offset) / sizeof *commands;
    const unsigned per_slot = 1u << RSPQ_OVERLAY_CMD_BITS;
    for (unsigned i = 0; i < available && i < RSPQ_MAX_OVERLAY_COMMAND_COUNT; ++i) {
        if (!commands[i]) {
            return (i + per_slot - 1) / per_slot;
        }
    }
    return 0;
}

static void ki_crash_rsp_name(char dest[KI_CRASH_RSP_NAME], const char *name) {
    memset(dest, 0, KI_CRASH_RSP_NAME);
    if (name) {
        for (unsigned i = 0; i < KI_CRASH_RSP_NAME - 1 && name[i]; ++i) {
            dest[i] = name[i];
        }
    }
}

static KiCrashRspEvent *ki_crash_rsp_event(unsigned operation, unsigned slot, unsigned span,
                                           const char *name, uintptr_t caller) {
    KiCrashRspEvent *event = &ki_crash_rsp_events[ki_crash_rsp_next];
    *event = (KiCrashRspEvent){
        .operation = operation,
        .slot = slot,
        .span = span,
        .arena = ki_crash_match.arena,
        .bout = ki_crash_match.bout,
        .tick = ki_crash_rsp_session_tick ? *ki_crash_rsp_session_tick : ki_crash_match.tick,
        .caller = caller,
    };
    ki_crash_rsp_name(event->name, name);
    ki_crash_rsp_next = (ki_crash_rsp_next + 1) % KI_CRASH_RSP_EVENTS;
    if (ki_crash_rsp_count < KI_CRASH_RSP_EVENTS) {
        ++ki_crash_rsp_count;
    }
    return event;
}

uint32_t __real_rspq_overlay_register(rsp_ucode_t *ucode);
void __real_rspq_overlay_register_static(rsp_ucode_t *ucode, uint32_t id);
void __real_rspq_overlay_unregister(uint32_t id);
void __real_rspq_close(void);

uint32_t __wrap_rspq_overlay_register(rsp_ucode_t *ucode) {
    const char *name = ucode ? ucode->name : NULL;
    const unsigned span = ki_crash_rsp_span(ucode);
    KiCrashRspEvent *event = ki_crash_rsp_event(KI_RSP_REGISTERING, 0, span, name,
                                                (uintptr_t)__builtin_return_address(0));
    const uint32_t id = __real_rspq_overlay_register(ucode);
    const unsigned slot = id >> RSPQ_OVERLAY_ID_SHIFT;
    ki_crash_rsp_owners[slot] = (KiCrashRspOwner){name, span};
    event->slot = slot;
    event->operation = KI_RSP_REGISTERED;
    return id;
}

void __wrap_rspq_overlay_register_static(rsp_ucode_t *ucode, uint32_t id) {
    const char *name = ucode ? ucode->name : NULL;
    const unsigned span = ki_crash_rsp_span(ucode);
    const unsigned slot = id >> RSPQ_OVERLAY_ID_SHIFT;
    KiCrashRspEvent *event = ki_crash_rsp_event(KI_RSP_REGISTERING, slot, span, name,
                                                (uintptr_t)__builtin_return_address(0));
    __real_rspq_overlay_register_static(ucode, id);
    ki_crash_rsp_owners[slot] = (KiCrashRspOwner){name, span};
    event->operation = KI_RSP_REGISTERED;
}

void __wrap_rspq_overlay_unregister(uint32_t id) {
    const unsigned slot = id >> RSPQ_OVERLAY_ID_SHIFT;
    const KiCrashRspOwner owner = ki_crash_rsp_owners[slot];
    KiCrashRspEvent *event = ki_crash_rsp_event(KI_RSP_RELEASING, slot, owner.span, owner.name,
                                                (uintptr_t)__builtin_return_address(0));
    __real_rspq_overlay_unregister(id);
    ki_crash_rsp_owners[slot] = (KiCrashRspOwner){0};
    event->operation = KI_RSP_RELEASED;
}

void __wrap_rspq_close(void) {
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    __real_rspq_close();
    memset(ki_crash_rsp_owners, 0, sizeof ki_crash_rsp_owners);
    ki_crash_rsp_event(KI_RSP_CLOSED, 0, 0, NULL, caller);
}

static uint32_t ki_crash_rsp_write(uint32_t address, const void *data, unsigned bytes) {
    const uint8_t *source = data;
    for (unsigned i = 0; i < bytes; i += 4, address += 4) {
        uint32_t word;
        memcpy(&word, source + i, sizeof word);
        io_write(address, word);
    }
    return address;
}

static void ki_crash_save_rsp_overlays(void) {
    const uint32_t page = KI_CRASH_RSP_ADDRESS;
    io_write(page, 0);
    io_write(page + 4, ki_crash_rsp_count);
    uint32_t address = page + 8;
    for (unsigned slot = 1; slot < RSPQ_MAX_OVERLAYS; ++slot) {
        const KiCrashRspOwner owner = ki_crash_rsp_owners[slot];
        char name[KI_CRASH_RSP_NAME];
        ki_crash_rsp_name(name, owner.name);
        io_write(address, owner.span);
        address = ki_crash_rsp_write(address + 4, name, sizeof name);
    }
    unsigned slot =
        (ki_crash_rsp_next + KI_CRASH_RSP_EVENTS - ki_crash_rsp_count) % KI_CRASH_RSP_EVENTS;
    for (unsigned i = 0; i < ki_crash_rsp_count; ++i) {
        address = ki_crash_rsp_write(address, &ki_crash_rsp_events[slot], sizeof(KiCrashRspEvent));
        slot = (slot + 1) % KI_CRASH_RSP_EVENTS;
    }
    io_write(page, KI_CRASH_RSP_MAGIC);
}
