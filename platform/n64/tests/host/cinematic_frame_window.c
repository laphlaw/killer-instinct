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
