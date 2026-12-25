#import <Foundation/Foundation.h>
#include "platform/desktop/shared/app_options.h"
#include <assert.h>

/* Stage lookup has its own tests. This fixture never requests a stage. */
int ki_stage_index(const char *key) {
    (void)key;
    assert(!"Unexpected stage lookup in arcade options test");
    return -1;
}

int main(void) {
    @autoreleasepool {
        KiAppOptions o;
        const char *plain[] = {"ki"};
        assert(!ki_app_options_parse(&o, 1, plain) && o.sessionEnabled && o.cabinet &&
               !o.versusRequested);
        for (unsigned i = 0; i < 3; ++i) {
            const char *names[] = {"remastered", "enhanced", "remix"};
            const char *args[] = {"ki", "--presentation", names[i]};
            assert(!ki_app_options_parse(&o, 3, args));
        }
        const char *arcade[] = {"ki", "--arcade", "--headless", "--ticks", "1"};
        assert(!ki_app_options_parse(&o, 5, arcade) && o.sessionEnabled && !o.versusRequested);
        const char *alias[] = {"ki", "--original-ai-arcade", "--headless", "--ticks", "1"};
        assert(!ki_app_options_parse(&o, 5, alias) && o.sessionEnabled && !o.versusRequested);
        const char *versus[] = {"ki", "--versus"};
        assert(!ki_app_options_parse(&o, 2, versus) && o.sessionEnabled && o.versusRequested &&
               !o.cabinet);
        const char *lab[] = {"ki", "--lab", "--cpu-mask", "2"};
        assert(!ki_app_options_parse(&o, 4, lab) && !o.sessionEnabled && o.labCpuMask == 2);
        const char *retired[] = {"ki", "--original-ai-cinder"};
        assert(ki_app_options_parse(&o, 2, retired) == 2);
        const char *raw[] = {"ki", "--lab", "--cpu-mask", "3"};
        assert(!ki_app_options_parse(&o, 4, raw) && !o.sessionEnabled && o.labCpuMask == 3);
        puts("ARCADE_OPTIONS_PASS default_one_cpu_engine arcade_alias versus_humans "
             "lab_actor_flags explicit_removed_mode");
    }
}
