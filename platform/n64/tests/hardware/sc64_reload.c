/* Real AUX dispatcher with a fake cart: ordering is part of the protocol. */
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#define KI_N64_SC64_TEST 1
#include "platform/n64/src/io/sc64_reload.c"

static uint32_t cart_id, messages[8], replies[8];
static unsigned head, count, reply_count, reads, writes, stops, boots;
static bool stopped;
static jmp_buf boot_return;

uint32_t io_read(uint32_t address) {
    ++reads;
    if (address == SC64_IDENTIFIER) {
        return cart_id;
    }
    if (address == SC64_SCR) {
        return head < count ? SC64_AUX_PENDING : 0;
    }
    assert(address == SC64_AUX && head < count);
    return messages[head];
}

void io_write(uint32_t address, uint32_t value) {
    ++writes;
    if (address == SC64_KEY) {
        return;
    }
    if (address == SC64_IRQ) {
        if (value == SC64_AUX_CLEAR) {
            ++head;
        } else {
            assert(value == (SC64_AUX_CLEAR | (1u << 9)));
        }
        return;
    }
    assert(address == SC64_AUX && reply_count < 8);
    if (value == SC64_HALT || value == SC64_REBOOT) {
        assert(stopped);
    }
    replies[reply_count++] = value;
}

static void quiesce(void) {
    assert(!stopped);
    stopped = true;
    ++stops;
}

static void warmboot(void) {
    assert(stopped);
    ++boots;
    longjmp(boot_return, 1);
}

static void reset(bool sc64) {
    cart_id = sc64 ? 0x53437632 : 0;
    head = count = reply_count = reads = writes = stops = boots = 0;
    stopped = false;
    ki_n64_sc64_reload_init();
}

static void run_to_boot(void) {
    if (!setjmp(boot_return)) {
        ki_n64_sc64_reload_poll();
        assert(!"Reboot must not return to gameplay");
    }
    assert(stops == 1 && boots == 1 && head == count);
}

int main(void) {
    reset(false);
    unsigned before = reads + writes;
    for (unsigned i = 0; i < 1000; ++i) {
        ki_n64_sc64_reload_poll();
    }
    assert(reads + writes == before); /* Non-SC64 runtime does zero MMIO. */
    reset(true);
    ki_n64_sc64_reload_poll();
    assert(!stops && !reply_count);
    messages[0] = SC64_PING;
    count = 1;
    ki_n64_sc64_reload_poll();
    assert(!stops && reply_count == 1 && replies[0] == SC64_PING);
    reset(true);
    messages[0] = 0x12345678;
    count = 1;
    ki_n64_sc64_reload_poll();
    assert(!stops && !reply_count && head == 1); /* Unknown messages aren't acknowledged. */
    reset(true);
    messages[0] = SC64_REBOOT;
    count = 1;
    run_to_boot();
    assert(reply_count == 1 && replies[0] == SC64_REBOOT);
    reset(true);
    uint32_t upload[] = {SC64_HALT, SC64_PING, SC64_HALT, 0x12345678, SC64_REBOOT};
    memcpy(messages, upload, sizeof upload);
    count = 5;
    run_to_boot();
    uint32_t expected[] = {SC64_HALT, SC64_PING, SC64_HALT, SC64_REBOOT};
    assert(reply_count == 4 && !memcmp(replies, expected, sizeof expected));
    puts("SC64 protocol: absent cart, idle, ping, unknown, direct reboot and halted upload "
         "ordering passed");
}
