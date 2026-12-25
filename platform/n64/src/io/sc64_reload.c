/* SummerCart64 AUX upload protocol:
 * https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/01_memory_map.md
 * Deliberately polled, so halt is acknowledged only at a safe frame boundary.
 * Soft boot targets this project's libdragon IPL3, not arbitrary retail CICs. */
#include "sc64_reload.h"
#ifdef KI_N64_SC64_TEST
#include "platform/n64/tests/hardware/sc64_reload_test_api.h"
#else
#include <libdragon.h>
#endif

#define SC64_SCR 0x1fff0000u
#define SC64_IDENTIFIER 0x1fff000cu
#define SC64_KEY 0x1fff0010u
#define SC64_IRQ 0x1fff0014u
#define SC64_AUX 0x1fff0018u
#define SC64_AUX_PENDING (1u << 23)
#define SC64_AUX_CLEAR (1u << 28)
#define SC64_PING 0xff000000u
#define SC64_HALT 0xff000001u
#define SC64_REBOOT 0xff000002u

static bool present;
static void quiesce(void);
static void warmboot(void) __attribute__((noreturn));

void ki_n64_sc64_reload_init(void) {
    io_write(SC64_KEY, 0);
    io_write(SC64_KEY, 0x5f554e4c);
    io_write(SC64_KEY, 0x4f434b5f);
    present = io_read(SC64_IDENTIFIER) == 0x53437632;
    /* AUX pending can be polled with its cartridge interrupt masked. */
    if (present) {
        io_write(SC64_IRQ, SC64_AUX_CLEAR | (1u << 9));
    }
}

static bool receive(uint32_t *message) {
    if (!(io_read(SC64_SCR) & SC64_AUX_PENDING)) {
        return false;
    }
    *message = io_read(SC64_AUX);
    io_write(SC64_IRQ, SC64_AUX_CLEAR);
    return true;
}

void ki_n64_sc64_reload_poll(void) {
    uint32_t message;
    if (!present || !receive(&message)) {
        return;
    }
    if (message == SC64_PING) {
        io_write(SC64_AUX, message);
        return;
    }
    if (message != SC64_HALT && message != SC64_REBOOT) {
        return;
    }

    quiesce();
    io_write(SC64_AUX, message);
    if (message == SC64_REBOOT) {
        warmboot();
    }
    /* From this acknowledgement onwards the ROM can change underneath us.
     * No simulation, asset reads, DMA callbacks, rendering or audio may resume.
     * A failed/disconnected upload intentionally leaves the console halted. */
    for (;;) {
        if (!receive(&message)) {
            continue;
        }
        if (message == SC64_PING || message == SC64_HALT || message == SC64_REBOOT) {
            io_write(SC64_AUX, message);
        }
        if (message == SC64_REBOOT) {
            warmboot();
        }
    }
}

#ifndef KI_N64_SC64_TEST
#include "records_store.h"

#define REG(address) (*(volatile uint32_t *)(address))

static void quiesce(void) {
    /* Flush both graphics engines with their interrupt handlers still alive. */
    rdpq_sync_full(NULL, NULL);
    rspq_wait();
    /* Finish the bounded EEPROM job before shutting down Joybus. */
    ki_n64_eeprom_drain();
    joypad_close();
    audio_close();
    rdpq_close();
    rspq_close();
    display_close();
    dma_wait();
    disable_interrupts();
    /* No new callbacks can enqueue SI/PI work after this point. */
    while (REG(0xa4800018) & 3) {
    } /* SI DMA / I/O busy */
    while (REG(0xa4600010) & 3) {
    } /* PI DMA / I/O busy */
    REG(0xa4800018) = 0;
}

/* Position-independent CPU trampoline, copied into RSP IMEM before jumping.
 * libdragon's warm IPL3 clears RDRAM and both caches, so neither the old stack
 * nor a return address in the old program may be used once IPL3 starts.
 * IPL2 register contract: SDK boot/boot_trampoline.S and boot/ipl3.c.
 * a0 = current TV type; a1 = corresponding PIF version. */
__asm__(".pushsection .text.ki_sc64_trampoline,\"ax\",@progbits\n"
        ".balign 4\n"
        ".global ki_sc64_trampoline_start, ki_sc64_trampoline_end\n"
        ".set push\n.set noreorder\n"
        "ki_sc64_trampoline_start:\n"
        "lui $t0, 0x3400\nmtc0 $t0, $12\nnop\nnop\n"
        "ctc1 $zero, $31\n"
        "move $s3, $zero\nmove $s4, $a0\nli $s5, 1\n"
        "li $s6, 0x3f\nmove $s7, $a1\n"
        "lui $sp, 0xa400\nori $sp, $sp, 0x1ff0\n"
        "lui $ra, 0xa400\nori $ra, $ra, 0x1550\n"
        "move $t1, $zero\nli $t2, 0x40\n"
        "lui $t3, 0xa400\nori $t3, $t3, 0x40\n"
        "jr $t3\nnop\n"
        "ki_sc64_trampoline_end:\n.set pop\n.popsection\n");
extern const uint32_t ki_sc64_trampoline_start[], ki_sc64_trampoline_end[];

static void warmboot(void) {
    unsigned tv = get_tv_type();
    unsigned version = tv == TV_PAL ? 6 : tv == TV_MPAL ? 4 : 1;
    /* Reset halted RSP status, semaphore and instruction pointer. RDRAM's RI
     * configuration stays active: libdragon explicitly supports warm boot. */
    REG(0xa4040010) = 0xaaaaadu; /* halt, clear broke/interrupt/sstep/signals */
    while (REG(0xa4040018)) {
    }
    REG(0xa404001c) = 0;
    REG(0xa4080000) = 0;
    REG(0xa4600010) = 3;     /* PI reset + acknowledge */
    REG(0xa430000c) = 0x555; /* mask all MI interrupt sources */
    REG(0xa4500008) = 0;     /* AI DMA off */
    REG(0xa4400000) = 0;     /* VI disabled before resetting its timings */
    for (unsigned offset = 4; offset <= 0x34; offset += 4) {
        REG(0xa4400000 + offset) = 0;
    }

    /* Read the newly uploaded cartridge, never cached bytes from the old ROM.
     * No malloc, large stack allocation or USB library ROM-buffer reservation. */
    for (unsigned offset = 0x40; offset < 0x1000; offset += 4) {
        REG(0xa4000000 + offset) = io_read(0x10000000 + offset);
    }
    unsigned words = ki_sc64_trampoline_end - ki_sc64_trampoline_start;
    for (unsigned i = 0; i < words; ++i) {
        REG(0xa4001000 + i * 4) = ki_sc64_trampoline_start[i];
    }
    asm volatile("sync" ::: "memory");
    ((void (*)(unsigned, unsigned))0xa4001000)(tv, version);
    __builtin_unreachable();
}
#endif

#ifdef KI_N64_RELOAD_SELFTEST
void ki_n64_sc64_reload_selftest(void) {
    quiesce();
    warmboot();
}
#endif
