#import "platform/desktop/shared/crash_diagnostics.h"
#include "platform/desktop/game/stage.h"
#include <CommonCrypto/CommonDigest.h>
#include <sys/stat.h>
#include <sys/ucontext.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <uuid/uuid.h>
#include <limits.h>

static NSString *directory;
static FILE *ai;
static bool ownsRuntime;
static int events = -1, fault = -1;
static uint64_t sequence, completed;
static unsigned checkpointOrdinal;
static unsigned char alternateStack[64 * 1024];
static const char columns[] =
    "sequence,phase,game_tick,session_tick,session_phase,bout,stage,stage_rng,session_rng,held0,"
    "held1,edges0,edges1,start,back,credits,coin_serial,character0,character1,action0,action1,x0,"
    "x1,height0,height1,life0,life1,error0,error1,effects_error,ai_pc,ai_read,ai_rng,ai_draws,ai_"
    "stopped\n";

static bool writeAll(int fd, const void *data, size_t n) {
    const unsigned char *p = data;
    while (n) {
        ssize_t wrote = write(fd, p, n);
        if (wrote < 0 && errno == EINTR) {
            continue;
        }
        if (wrote <= 0) {
            return false;
        }
        p += wrote;
        n -= (size_t)wrote;
    }
    return true;
}

static char *number(char *p, uintptr_t v, unsigned base) {
    char digits[32];
    unsigned n = 0;
    do {
        digits[n++] = "0123456789abcdef"[v % base];
        v /= base;
    } while (v);
    while (n) {
        *p++ = digits[--n];
    }
    return p;
}

/* No stdio, allocation, Foundation, game serialization or unwinding in a fault
 * handler. Keep the original signal/PC, then allow the ordinary fatal signal. */
static void fatalSignal(int sig, siginfo_t *info, void *context) {
    char line[192], *p = line;
    const char *prefix = "fatal_signal=";
    while (*prefix) {
        *p++ = *prefix++;
    }
    p = number(p, (unsigned)sig, 10);
    *p++ = ' ';
    *p++ = 'p';
    *p++ = 'c';
    *p++ = '=';
    uintptr_t pc = 0;
#if defined(__arm64__)
    if (context) {
        pc = (uintptr_t)((ucontext_t *)context)->uc_mcontext->__ss.__pc;
    }
#elif defined(__x86_64__)
    if (context) {
        pc = (uintptr_t)((ucontext_t *)context)->uc_mcontext->__ss.__rip;
    }
#endif
    p = number(p, pc, 16);
    const char *address = " address=";
    while (*address) {
        *p++ = *address++;
    }
    p = number(p, (uintptr_t)(info ? info->si_addr : NULL), 16);
    *p++ = '\n';
    if (fault >= 0) {
        (void)write(fault, line, (size_t)(p - line));
    }
    (void)write(STDERR_FILENO, line, (size_t)(p - line));
    (void)kill(getpid(), sig); /* SA_RESETHAND; pending signal terminates on return. */
}

static void exception(NSException *e) {
    fprintf(stderr, "UNCAUGHT_EXCEPTION %s: %s\n%s\n", e.name.UTF8String, e.reason.UTF8String,
            [e.callStackSymbols componentsJoinedByString:@"\n"].UTF8String);
}

static NSString *digest(NSData *data) {
    unsigned char bytes[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes, (CC_LONG)data.length, bytes);
    NSMutableString *s = [NSMutableString string];
    for (unsigned i = 0; i < sizeof bytes; ++i) {
        [s appendFormat:@"%02x", bytes[i]];
    }
    return s;
}

static NSArray *loadedImages(void) {
    NSMutableArray *images = [NSMutableArray array];
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
        const struct mach_header_64 *h = (const void *)_dyld_get_image_header(i);
        if (!h || h->magic != MH_MAGIC_64) {
            continue;
        }
        NSString *identity = @"unavailable";
        const struct load_command *command = (const void *)(h + 1);
        for (uint32_t c = 0; c < h->ncmds; ++c) {
            if (command->cmdsize < sizeof *command) {
                break;
            }
            if (command->cmd == LC_UUID && command->cmdsize >= sizeof(struct uuid_command)) {
                char text[37];
                uuid_unparse_lower(((const struct uuid_command *)command)->uuid, text);
                identity = @(text);
                break;
            }
            command = (const void *)((const char *)command + command->cmdsize);
        }
        [images addObject:@{
            @"path" : @(_dyld_get_image_name(i)),
            @"load_address" : @((uintptr_t)h),
            @"slide" : @(_dyld_get_image_vmaddr_slide(i)),
            @"uuid" : identity
        }];
    }
    return images;
}

static void json(NSDictionary *object, NSString *path) {
    NSError *error = nil;
    NSData *data = [NSJSONSerialization dataWithJSONObject:object
                                                   options:NSJSONWritingPrettyPrinted
                                                     error:&error];
    if (!data || ![data writeToFile:path options:NSDataWritingAtomic error:&error]) {
        fprintf(stderr, "DIAGNOSTICS write_failed path=%s reason=%s\n",
                path.fileSystemRepresentation, error.localizedDescription.UTF8String);
    }
}

static void exited(void) {
    if (!directory) {
        return;
    }
    /* An atexit witness means ordinary process exit, not necessarily success. */
    int fd = open(
        [[directory stringByAppendingPathComponent:@"process-exit.txt"] fileSystemRepresentation],
        O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (fd >= 0) {
        const char text[] =
            "Ordinary process exit reached. Check runtime.log for errors or MAC_RESULT.\n";
        writeAll(fd, text, sizeof text - 1);
        close(fd);
    }
}

static void retainRuns(NSString *root) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSMutableArray *old = [NSMutableArray array];
    for (NSString *name in [fm contentsOfDirectoryAtPath:root error:nil]) {
        if (![name hasPrefix:@"run-"]) {
            continue;
        }
        NSString *path = [root stringByAppendingPathComponent:name];
        NSData *bytes =
            [NSData dataWithContentsOfFile:[path stringByAppendingPathComponent:@"metadata.json"]];
        NSDictionary *m =
            bytes ? [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil] : nil;
        if (![m isKindOfClass:NSDictionary.class] || ![m[@"diagnostics_schema"] isEqual:@1]) {
            continue;
        }
        pid_t pid = [m[@"pid"] intValue];
        if (pid > 0 && (kill(pid, 0) == 0 || errno == EPERM)) {
            continue;
        }
        [old addObject:path];
    }
    [old sortUsingSelector:@selector(compare:)];
    /* Keep the nine newest inactive runs plus this run; never remove live runs. */
    while (old.count > 9) {
        [fm removeItemAtPath:old[0] error:nil];
        [old removeObjectAtIndex:0];
    }
}

/* Reads --no-diagnostics and --diagnostics-dir. False when diagnostics stay off. */
static bool diagnosticsWanted(int argc, const char **argv, NSString **root) {
    bool test = false, disabled = false;
    *root = nil;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--no-diagnostics")) {
            disabled = true;
        }
        if (!strcmp(argv[i], "--headless") || !strcmp(argv[i], "--window-test") ||
            !strcmp(argv[i], "--stage-check")) {
            test = true;
        }
        if (!strcmp(argv[i], "--diagnostics-dir") && i + 1 < argc) {
            *root = @(argv[++i]);
        }
    }
    return !disabled && !(test && !*root);
}

/* Links an explicit stderr file as runtime.log, or redirects stderr into a new
 * one. Sets the external file, if any. False when stderr cannot be redirected. */
static bool attachRuntimeLog(NSString *path, NSString *runtime, NSString **externalStderr) {
    struct stat current;
    char existingPath[PATH_MAX];
    if (!fstat(STDERR_FILENO, &current) && S_ISREG(current.st_mode) &&
        fcntl(STDERR_FILENO, F_GETPATH, existingPath) == 0) {
        /* Honor explicit launcher/terminal stderr files. A hard link keeps
         * their original location and this run's diagnostic view identical. */
        *externalStderr = @(existingPath);
        if (link(existingPath, runtime.fileSystemRepresentation) != 0) {
            [NSFileManager.defaultManager createSymbolicLinkAtPath:runtime
                                               withDestinationPath:*externalStderr
                                                             error:nil];
        }
    } else {
        int fd = open(runtime.fileSystemRepresentation, O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (fd < 0) {
            return false;
        }
        fprintf(stderr, "DIAGNOSTICS directory=%s\n", path.fileSystemRepresentation);
        fflush(stderr);
        if (dup2(fd, STDERR_FILENO) < 0) {
            close(fd);
            return false;
        }
        close(fd);
        ownsRuntime = true;
    }
    return true;
}

static void saveRunMetadata(int argc, const char **argv, NSString *path, NSString *runtime,
                            NSString *externalStderr, NSDateFormatter *date) {
    NSMutableArray *arguments = [NSMutableArray array];
    for (int i = 0; i < argc; ++i) {
        [arguments addObject:@(argv[i])];
    }
    NSString *binary = NSBundle.mainBundle.executablePath ?: @(argv[0]);
    NSData *image = [NSData dataWithContentsOfFile:binary
                                           options:NSDataReadingMappedIfSafe
                                             error:nil];
    json(
        @{
            @"diagnostics_schema" : @1,
            @"pid" : @(getpid()),
            @"started_utc" : [date stringFromDate:NSDate.date],
            @"arguments" : arguments,
            @"runtime_log_source" : externalStderr ?: runtime,
            @"managed_runtime_log" : @(ownsRuntime),
            @"executable" : binary,
            @"executable_sha256" : image ? digest(image) : @"unavailable",
            @"os" : NSProcessInfo.processInfo.operatingSystemVersionString,
            @"loaded_images" : loadedImages(),
            @"resources" : NSBundle.mainBundle.resourcePath ?: @"unavailable",
            @"macos_crash_reports" : [NSHomeDirectory()
                stringByAppendingPathComponent:@"Library/Logs/DiagnosticReports"],
            @"limits" : @"10 inactive/current runs; two generations each: managed runtime2MiB, "
                        @"inputs/events4MiB, AI8MiB; two checkpoints; explicit external traces "
                        @"retain caller policy",
            @"scope" : @"Recent diagnostic inputs and Game/stage checkpoints. Complete "
                       @"host-session/AI/device replay is not serialized."
        },
        [path stringByAppendingPathComponent:@"metadata.json"]);
}

static void installFatalSignals(void) {
    stack_t stack = {.ss_sp = alternateStack, .ss_size = sizeof alternateStack};
    if (sigaltstack(&stack, NULL) == 0) {
        struct sigaction action = {0};
        action.sa_sigaction = fatalSignal;
        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
        const int signals[] = {SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGFPE};
        for (unsigned i = 0; i < sizeof signals / sizeof *signals; ++i) {
            sigaction(signals[i], &action, NULL);
        }
    }
}

void ki_diagnostics_start(int argc, const char **argv) {
    NSString *root;
    if (!diagnosticsWanted(argc, argv, &root)) {
        return;
    }
    if (!root) {
        root =
            [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs/Killer Instinct/runs"];
    }
    NSDateFormatter *date = [NSDateFormatter new];
    date.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    date.timeZone = [NSTimeZone timeZoneForSecondsFromGMT:0];
    date.dateFormat = @"yyyyMMdd'T'HHmmssSSS'Z'";
    NSString *name = [NSString stringWithFormat:@"run-%@-%d-%@", [date stringFromDate:NSDate.date],
                                                getpid(), NSUUID.UUID.UUIDString];
    NSString *path = [root stringByAppendingPathComponent:name];
    NSError *error = nil;
    if (![NSFileManager.defaultManager createDirectoryAtPath:path
                                 withIntermediateDirectories:YES
                                                  attributes:@{
                                                      NSFilePosixPermissions : @0700
                                                  }
                                                       error:&error]) {
        fprintf(stderr, "DIAGNOSTICS unavailable: %s\n", error.localizedDescription.UTF8String);
        return;
    }
    NSString *runtime = [path stringByAppendingPathComponent:@"runtime.log"], *externalStderr = nil;
    if (!attachRuntimeLog(path, runtime, &externalStderr)) {
        return;
    }
    setvbuf(stderr, NULL, _IONBF, 0);
    directory = path;
    events = open([[path stringByAppendingPathComponent:@"events.csv"] fileSystemRepresentation],
                  O_WRONLY | O_CREAT | O_APPEND, 0600);
    fault = open([[path stringByAppendingPathComponent:@"fault.txt"] fileSystemRepresentation],
                 O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (events >= 0) {
        writeAll(events, columns, sizeof columns - 1);
    }
    if (events < 0 || fault < 0) {
        fprintf(stderr, "DIAGNOSTICS partial_setup events=%d fault=%d errno=%d\n", events, fault,
                errno);
    }
    saveRunMetadata(argc, argv, path, runtime, externalStderr, date);
    installFatalSignals();
    NSSetUncaughtExceptionHandler(exception);
    atexit(exited);
    retainRuns(root);
    fprintf(stderr, "DIAGNOSTICS ready pid=%d directory=%s\n", getpid(),
            path.fileSystemRepresentation);
}

NSString *ki_diagnostics_directory(void) {
    return directory;
}

FILE *ki_diagnostics_ai_log(void) {
    if (!directory) {
        return NULL;
    }
    if (!ai) {
        ai = fopen([[directory stringByAppendingPathComponent:@"ai.log"] fileSystemRepresentation],
                   "w");
        if (ai) {
            setvbuf(ai, NULL, _IOLBF, 0);
        }
    }
    return ai;
}

static void rotate(int fd, NSString *name, off_t limit, FILE *stream) {
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size < limit) {
        return;
    }
    if (stream) {
        fflush(stream);
    }
    NSString *path = [directory stringByAppendingPathComponent:name];
    NSString *previous = [path stringByAppendingString:@".previous"];
    if (rename(path.fileSystemRepresentation, previous.fileSystemRepresentation)) {
        return;
    }
    int next = open(path.fileSystemRepresentation, O_CREAT | O_WRONLY | O_APPEND, 0600);
    if (next < 0) {
        return;
    }
    if (dup2(next, fd) >= 0) {
        if (stream) {
            clearerr(stream);
            fseeko(stream, 0, SEEK_SET);
        }
        if (fd == events) {
            writeAll(events, columns, sizeof columns - 1);
        }
    }
    close(next);
}

void ki_diagnostics_maintain(void) {
    static unsigned calls;
    if (!directory || ++calls % 60) {
        return;
    }
    @autoreleasepool {
        rotate(events, @"events.csv", 4 * 1024 * 1024, NULL);
        if (ownsRuntime) {
            rotate(STDERR_FILENO, @"runtime.log", 2 * 1024 * 1024, stderr);
        }
        if (ai) {
            rotate(fileno(ai), @"ai.log", 8 * 1024 * 1024, ai);
        }
    }
}

void ki_diagnostics_event(const char *phase, const KiGame *g, const KiSession *s,
                          const unsigned held[2], const unsigned edges[2], bool start, bool back,
                          const KiArcadeAi *driver) {
    if (events < 0) {
        return;
    }
    const KiSimulation *v = &g->simulation;
    char line[1024];
    int n = snprintf(
        line, sizeof line,
        "%llu,%s,%u,%u,%u,%u,%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%d,%u,%u,%u,%u,%"
        "u,%u,%u,%u,%u,%u\n",
        (unsigned long long)++sequence, phase, v->tick, s->ticks, s->phase, s->bout, ki_stage_key(),
        s->stage_rng, s->rng, held[0], held[1], edges[0], edges[1], start, back, s->credits,
        s->cabinet_coin_serial, v->fighters[0].character, v->fighters[1].character,
        g->combat.players[0].action, g->combat.players[1].action, v->fighters[0].x_q8,
        v->fighters[1].x_q8, v->fighters[0].shadow_height_q8, v->fighters[1].shadow_height_q8,
        g->combat.vitals[0].life_q8, g->combat.vitals[1].life_q8, g->combat.players[0].error,
        g->combat.players[1].error, g->effects.errors, driver->source_pc, driver->read_address,
        driver->rng_state, driver->draws, driver->stopped);
    if (n > 0 && (size_t)n < sizeof line) {
        writeAll(events, line, (size_t)n);
    }
}

void ki_diagnostics_checkpoint(const KiGame *g, const KiSession *s) {
    if (!directory || completed++ % 300) {
        return;
    }
    @autoreleasepool {
        /* Called after an existing visual tick; do not force painting or advance a
         * scene just to obtain diagnostics. A rejected save is logged, not fatal. */
        size_t n = ki_stage_save(g, NULL, 0);
        if (!n || n > 8 * 1024 * 1024) {
            fprintf(stderr, "DIAGNOSTICS checkpoint_unavailable tick=%u bytes=%zu\n",
                    g->simulation.tick, n);
            return;
        }
        void *bytes = malloc(n);
        if (!bytes) {
            return;
        }
        size_t saved = ki_stage_save(g, bytes, n);
        NSData *data =
            saved == n ? [NSData dataWithBytesNoCopy:bytes length:n freeWhenDone:YES] : nil;
        if (!data) {
            free(bytes);
            return;
        }
        NSString *name = [NSString stringWithFormat:@"checkpoint-%08u.state", ++checkpointOrdinal];
        NSError *error = nil;
        if (![data writeToFile:[directory stringByAppendingPathComponent:name]
                       options:NSDataWritingAtomic
                         error:&error]) {
            fprintf(stderr, "DIAGNOSTICS checkpoint_write_failed %s\n",
                    error.localizedDescription.UTF8String);
            return;
        }
        NSDictionary *context = @{
            @"state" : name,
            @"state_sha256" : digest(data),
            @"event_sequence" : @(sequence),
            @"game_tick" : @(g->simulation.tick),
            @"session_tick" : @(s->ticks),
            @"session_phase" : @(s->phase),
            @"bout" : @(s->bout),
            @"stage" : @(ki_stage_key()),
            @"stage_rng" : @(s->stage_rng),
            @"session_rng" : @(s->rng),
            @"scope" : @"Game and imported stage state; host session, audio and original-AI driver "
                       @"are separate witnesses, not restorable here."
        };
        json(context,
             [[directory stringByAppendingPathComponent:name] stringByAppendingString:@".json"]);
        json(context, [directory stringByAppendingPathComponent:@"latest-checkpoint.json"]);
        if (checkpointOrdinal > 2) {
            NSString *old =
                [NSString stringWithFormat:@"checkpoint-%08u.state", checkpointOrdinal - 2];
            [NSFileManager.defaultManager
                removeItemAtPath:[directory stringByAppendingPathComponent:old]
                           error:nil];
            [NSFileManager.defaultManager
                removeItemAtPath:[[directory stringByAppendingPathComponent:old]
                                     stringByAppendingString:@".json"]
                           error:nil];
        }
    }
}

void ki_diagnostics_clean_finish(void) {
    if (directory) {
        json(
            @{
                @"completed_ticks" : @(completed),
                @"last_event" : @(sequence),
                @"status" : @"finish reached"
            },
            [directory stringByAppendingPathComponent:@"finished.json"]);
    }
}
