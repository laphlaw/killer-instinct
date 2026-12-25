/* Starts the desktop game inside the macOS autorelease pool. */
#import <Cocoa/Cocoa.h>

#include "platform/desktop/shared/app.h"

int main(int argc, const char **argv) {
    @autoreleasepool {
        return ki_desktop_run(argc, argv);
    }
}
