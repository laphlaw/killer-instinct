#include "core/render/fighter_frame_bounds.h"
#include "platform/n64/src/io/clock_window.h"
#include "platform/n64/src/render/fighters/cinematic_frame_window.h"
#include "platform/n64/src/render/fighters/fighter_workspace.h"
#include <assert.h>
#include <string.h>

/* The last two frame entries reuse the second pose, one by offset and one by
 * the end-of-group marker. The final bytes belong to the native sprite data. */
static const uint8_t group[42] = {
    [0] = 79, [1] = 4,  [4] = sizeof group, [8] = 24,    [12] = 32, [16] = 32, [20] = sizeof group,
    [24] = 1, [32] = 2, [40] = 0xad,        [41] = 0xfe,
};
static uint8_t slot[32 + 10 + 272];
static unsigned reads;

static bool read_group(void *context, unsigned source, unsigned target, unsigned bytes) {
    (void)context;
    assert(source <= sizeof group && bytes <= sizeof group - source);
    assert(target <= sizeof slot && bytes <= sizeof slot - target);
    memcpy(slot + target, group + source, bytes);
    ++reads;
    return true;
}

static unsigned bank_reads;
static bool fail_read;

bool ki_n64_fighter_bank_read(const KiN64FighterBank *bank, uint32_t offset, void *dst,
                              unsigned n) {
    assert(!((uintptr_t)dst & 15));
    assert(offset <= bank->raw_bytes && n <= bank->raw_bytes - offset);
    ++bank_reads;
    memset(dst, bank->handle, n);
    return !fail_read;
}

static void check_clock_directory(void) {
    unsigned offset = 0;
    uint8_t dir[24] = {[2] = 4, [4] = 42, [8] = 32, [12] = 24, [16] = 32, [20] = 42};
    assert(ki_fighter_frame_span(dir, 4, 42, 1, &offset) == 10 && offset == 32);
    assert(ki_fighter_frame_span(dir, 4, 42, 2, &offset) == 8 && offset == 24);
    assert(ki_fighter_frame_span(dir, 4, 42, 3, &offset) == 10 && offset == 32);
    assert(!ki_fighter_frame_span(dir, 4, 42, 4, &offset));
    assert(!ki_fighter_frame_span(dir, 4, 42, 0, &offset));
    assert(!ki_fighter_frame_span(dir, 4, 42, 5, &offset));
    assert(!ki_fighter_frame_span(dir, 3, 42, 2, &offset));
    assert(!ki_fighter_frame_span(dir, 4, 43, 1, &offset));
    dir[12] = 23;
    assert(!ki_fighter_frame_span(dir, 4, 42, 2, &offset));
    dir[12] = 25;
    assert(!ki_fighter_frame_span(dir, 4, 42, 2, &offset));
}

static void check_clock_window(void) {
    static _Alignas(16) uint8_t bytes[KI_N64_CLOCK_WINDOW_BYTES];
    KiN64ClockWindow window = {.data = bytes};
    KiN64FighterBank body = {.handle = 1, .raw_bytes = sizeof bytes};
    KiN64FighterBank glow = {.handle = 2, .raw_bytes = sizeof bytes};
    assert(!ki_n64_clock_span(&window, &body, 0, 0));
    assert(!ki_n64_clock_span(&window, &body, 1, sizeof bytes));
    assert(ki_n64_clock_span(&window, &body, 42, 13)[12] == 1);
    assert(ki_n64_clock_span(&window, &glow, 42, 13)[12] == 2);
    assert(ki_n64_clock_span(&window, &body, 42, 13)[12] == 1 && bank_reads == 2);
    /* A failing read that wraps and overwrites both cached spans must
     * not let either one appear valid. */
    fail_read = true;
    assert(!ki_n64_clock_span(&window, &glow, 0, sizeof bytes));
    fail_read = false;
    assert(ki_n64_clock_span(&window, &body, 42, 13)[12] == 1);
    assert(ki_n64_clock_span(&window, &glow, 42, 13)[12] == 2 && bank_reads == 5);
    assert(!ki_n64_clock_temporary(&window, 0));
    assert(!ki_n64_clock_temporary(&window, sizeof bytes + 1));
    /* The failed transfer left the cursor in place. Refilled spans
     * occupy 32 and 48, so lend only the second span's region. */
    const size_t split = 48;
    uint8_t *temp = ki_n64_clock_temporary(&window, sizeof bytes - split);
    assert(temp == bytes + split);
    memset(temp, 0, sizeof bytes - split);
    assert(ki_n64_clock_span(&window, &body, 42, 13)[12] == 1 && bank_reads == 5);
    assert(ki_n64_clock_span(&window, &glow, 42, 13)[12] == 2 && bank_reads == 6);
    window = (KiN64ClockWindow){.data = bytes};
    body.handle = 3;
    assert(ki_n64_clock_span(&window, &body, 42, 13)[12] == 3 && bank_reads == 7);
}

static void check_clock_lease(void) {
    static _Alignas(16) uint8_t scratch[KI_N64_CLOCK_SCRATCH_BYTES];
    KiN64FighterWorkspace workspace = {0};
    assert(!ki_n64_workspace_clock_acquire(&workspace, sizeof scratch));
    assert(!ki_n64_workspace_can_lend(&workspace));
    workspace.scratch = scratch;
    assert(!ki_n64_workspace_clock_acquire(&workspace, 0));
    assert(!ki_n64_workspace_clock_acquire(&workspace, sizeof scratch + 1));
    assert(ki_n64_workspace_can_lend(&workspace));
    assert(ki_n64_workspace_clock_acquire(&workspace, sizeof scratch) == scratch);
    assert(!ki_n64_workspace_can_lend(&workspace));
    assert(!ki_n64_workspace_clock_acquire(&workspace, 1));
    ki_n64_workspace_clock_release(&workspace);
    assert(ki_n64_workspace_can_lend(&workspace));
    workspace.scratch = NULL;
    assert(!ki_n64_workspace_clock_acquire(&workspace, 1));
}

int main(void) {
    check_clock_lease();
    check_clock_window();
    check_clock_directory();
    KiN64CinematicWindow window = {0};
    KiN64CinematicPose pose =
        ki_n64_cinematic_pose(&window, slot, sizeof slot, sizeof group, 4, 1, read_group, NULL);
    assert(pose.offset == 24 && pose.bytes == 8 && !memcmp(pose.pixels, group + 24, 8));
    assert(reads == 2);

    /* A full pose plus the RSP read padding must fit before a transfer starts. */
    pose =
        ki_n64_cinematic_pose(&window, slot, sizeof slot - 1, sizeof group, 4, 2, read_group, NULL);
    assert(!pose.pixels && reads == 2);
    for (unsigned frame = 2; frame <= 4; ++frame) {
        pose = ki_n64_cinematic_pose(&window, slot, sizeof slot, sizeof group, 4, frame, read_group,
                                     NULL);
        assert(pose.offset == 32 && pose.bytes == 10 && !memcmp(pose.pixels, group + 32, 10));
        assert(reads == 3);
    }

    window = (KiN64CinematicWindow){0};
    pose =
        ki_n64_cinematic_pose(&window, slot, sizeof slot, sizeof group - 1, 4, 1, read_group, NULL);
    assert(!pose.pixels && !window.header_ready);
}
