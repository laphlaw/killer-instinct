/* Per-run Linux witnesses: bounded logs, executable SHA256, fatal-signal tail,
 * recent actual inputs and two Game/stage checkpoints. No game/decoder work in
 * signal handlers. Explicit external stderr retains the caller's log policy. */
// Keep every C layout assertion active when GCC parses the C owners in C++.
#define _Static_assert static_assert
#define _Alignof alignof
extern "C" {
#include "platform/desktop/shared/crash_diagnostics.h"
#include "platform/desktop/game/stage.h"
#include "platform/desktop/shared/sdl/host.h"
}
#include "third_party/nlohmann/json.hpp"
#include "third_party/picosha2/picosha2.h"
#include <filesystem>
#include <fstream>
#include <signal.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <fcntl.h>
#include <unistd.h>
#ifdef __linux__
#include <ucontext.h>
#endif
#include <ctime>
#include <cerrno>
using json = nlohmann::json;
namespace fs = std::filesystem;
static std::string directory;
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
    auto *p = (const unsigned char *)data;
    while (n) {
        ssize_t wrote = write(fd, p, n);
        if (wrote < 0 && errno == EINTR) {
            continue;
        }
        if (wrote <= 0) {
            return false;
        }
        p += wrote;
        n -= wrote;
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

static void fatalSignal(int sig, siginfo_t *info, void *context) {
    char line[192], *p = line;
    const char *prefix = "fatal_signal=";
    while (*prefix) {
        *p++ = *prefix++;
    }
    p = number(p, sig, 10);
    const char *label = " pc=";
    while (*label) {
        *p++ = *label++;
    }
    uintptr_t pc = 0;
#if defined(__linux__) && defined(__x86_64__)
    if (context) {
        pc = ((ucontext_t *)context)->uc_mcontext.gregs[REG_RIP];
    }
#elif defined(__linux__) && defined(__aarch64__)
    if (context) {
        pc = ((ucontext_t *)context)->uc_mcontext.pc;
    }
#endif
    p = number(p, pc, 16);
    const char *address = " address=";
    while (*address) {
        *p++ = *address++;
    }
    p = number(p, (uintptr_t)(info ? info->si_addr : nullptr), 16);
    *p++ = '\n';
    // Write all of the line, even if a signal interrupts the write. A failed
    // write has nowhere to be reported.
    if (fault >= 0) {
        writeAll(fault, line, p - line);
    }
    writeAll(STDERR_FILENO, line, p - line);
    (void)kill(getpid(), sig);
}

static void saveJson(const json &value, const fs::path &path) {
    auto s = value.dump(2) + "\n";
    if (!ki_sdl_write(path.c_str(), s.data(), s.size())) {
        fprintf(stderr, "DIAGNOSTICS write_failed path=%s errno=%d\n", path.c_str(), errno);
    }
}

static std::string digest(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return "unavailable";
    }
    picosha2::hash256_one_by_one hash;
    char chunk[8192];
    while (in) {
        in.read(chunk, sizeof chunk);
        hash.process(chunk, chunk + in.gcount());
    }
    hash.finish();
    return picosha2::get_hash_hex_string(hash);
}

static void exited() {
    if (directory.empty()) {
        return;
    }
    int fd = open((directory + "/process-exit.txt").c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) {
        const char msg[] =
            "Ordinary process exit reached. Check runtime.log for errors or MAC_RESULT.\n";
        writeAll(fd, msg, sizeof msg - 1);
        close(fd);
    }
}

/* Reads --no-diagnostics and --diagnostics-dir. False when diagnostics stay off. */
static bool diagnosticsWanted(int argc, const char **argv, fs::path &root) {
    bool test = false, disabled = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--no-diagnostics")) {
            disabled = true;
        }
        if (!strcmp(argv[i], "--headless") || !strcmp(argv[i], "--window-test") ||
            !strcmp(argv[i], "--stage-check")) {
            test = true;
        }
        if (!strcmp(argv[i], "--diagnostics-dir") && i + 1 < argc) {
            root = argv[++i];
        }
    }
    return !disabled && !(test && root.empty());
}

/* Creates this run's private directory under root. Returns the run's date stamp. */
static std::string createRunDirectory(const fs::path &root) {
    fs::create_directories(root);
    chmod(root.c_str(), 0700);
    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    std::tm utc;
    gmtime_r(&now.tv_sec, &utc);
    char date[64];
    strftime(date, sizeof date, "%Y%m%dT%H%M%S", &utc);
    char name[128];
    snprintf(name, sizeof name, "run-%s%03ldZ-%d-XXXXXX", date, now.tv_nsec / 1000000, getpid());
    std::string temp = (root / name).string();
    std::vector<char> writable(temp.begin(), temp.end());
    writable.push_back(0);
    if (!mkdtemp(writable.data())) {
        throw std::runtime_error("Cannot create diagnostics run");
    }
    directory = writable.data();
    return date;
}

/* Links an explicit stderr file as runtime.log, or redirects stderr into a new
 * one. Returns the external log, or empty when this run owns it. */
static std::string attachRuntimeLog(const fs::path &runtime) {
    std::string external;
#if defined(__linux__)
    struct stat st;
    char target[4096];
    ssize_t n = readlink("/proc/self/fd/2", target, sizeof target - 1);
    if (n > 0) {
        target[n] = 0;
        if (!fstat(2, &st) && S_ISREG(st.st_mode)) {
            external = target;
        }
    }
#endif
    if (!external.empty()) {
        std::error_code ec;
        fs::create_hard_link(external, runtime, ec);
        if (ec) {
            fs::create_symlink(external, runtime);
        }
    } else {
        int fd = open(runtime.c_str(), O_CREAT | O_WRONLY | O_APPEND, 0600);
        if (fd < 0) {
            throw std::runtime_error("Cannot open runtime log");
        }
        fprintf(stderr, "DIAGNOSTICS directory=%s\n", directory.c_str());
        fflush(stderr);
        if (dup2(fd, 2) < 0) {
            close(fd);
            throw std::runtime_error("Cannot redirect runtime log");
        }
        close(fd);
        ownsRuntime = true;
    }
    return external;
}

/* Points last-run.log at this run, keeping an older plain file aside. */
static void linkLatestRun(const fs::path &runtime, const std::string &date) {
    fs::path latest = ki_sdl_data_path("last-run.log");
    std::error_code ec;
    if (fs::exists(latest) && !fs::is_symlink(latest)) {
        fs::rename(latest, latest.string() + ".before-" + date, ec);
    } else {
        fs::remove(latest, ec);
    }
    fs::create_symlink(runtime, latest, ec);
}

static void saveRunMetadata(int argc, const char **argv, const std::string &date,
                            const fs::path &runtime, const std::string &external) {
    fs::path binary;
#if defined(__linux__)
    binary = fs::read_symlink("/proc/self/exe");
#else
    binary = fs::canonical(argv[0]);
#endif
    json args = json::array();
    for (int i = 0; i < argc; ++i) {
        args.push_back(argv[i]);
    }
    utsname os = {};
    uname(&os);
    json maps = json::array();
    std::ifstream mapfile("/proc/self/maps");
    std::string line;
    while (std::getline(mapfile, line)) {
        if (line.find(" r-xp ") != std::string::npos) {
            maps.push_back(line);
        }
    }
    saveJson({{"diagnostics_schema", 1},
              {"pid", getpid()},
              {"started_utc", date},
              {"arguments", args},
              {"executable", binary.string()},
              {"executable_sha256", digest(binary)},
              {"os", std::string(os.sysname) + " " + os.release + " " + os.machine},
              {"loaded_images", maps},
              {"runtime_log_source", external.empty() ? runtime.string() : external},
              {"managed_runtime_log", ownsRuntime},
              {"resources", binary.parent_path().string()},
              {"limits", "10 inactive/current runs; two generations: runtime2MiB, events4MiB, "
                         "AI8MiB; two checkpoints; explicit external stderr retains caller policy"},
              {"scope", "Recent diagnostic inputs and Game/stage checkpoints. Complete "
                        "host-session/AI/device replay is not serialized."}},
             fs::path(directory) / "metadata.json");
}

static void installFatalSignals() {
    stack_t stack = {};
    stack.ss_sp = alternateStack;
    stack.ss_size = sizeof alternateStack;
    if (!sigaltstack(&stack, nullptr)) {
        struct sigaction action = {};
        action.sa_sigaction = fatalSignal;
        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
        for (int sig : {SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGFPE}) {
            sigaction(sig, &action, nullptr);
        }
    }
}

/* Keeps the nine newest finished runs. */
static void pruneOldRuns(const fs::path &root) {
    std::vector<fs::path> old;
    for (const auto &item : fs::directory_iterator(root)) {
        if (item.path().filename().string().find("run-") != 0) {
            continue;
        }
        try {
            std::ifstream f(item.path() / "metadata.json");
            json meta;
            f >> meta;
            if (meta.value("diagnostics_schema", 0) != 1) {
                continue;
            }
            pid_t pid = meta.value("pid", 0);
            if (pid > 0 && (kill(pid, 0) == 0 || errno == EPERM)) {
                continue;
            }
            old.push_back(item.path());
        } catch (...) {
        }
    }
    std::sort(old.begin(), old.end());
    while (old.size() > 9) {
        fs::remove_all(old.front());
        old.erase(old.begin());
    }
}

extern "C" void ki_diagnostics_start(int argc, const char **argv) {
    try {
        fs::path root;
        if (!diagnosticsWanted(argc, argv, root)) {
            return;
        }
        if (root.empty()) {
            root = ki_sdl_data_path("runs/");
        }
        std::string date = createRunDirectory(root);
        fs::path runtime = fs::path(directory) / "runtime.log";
        std::string external = attachRuntimeLog(runtime);
        setvbuf(stderr, nullptr, _IONBF, 0);
        events = open((directory + "/events.csv").c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600);
        fault = open((directory + "/fault.txt").c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (events >= 0) {
            writeAll(events, columns, sizeof columns - 1);
        }
        linkLatestRun(runtime, date);
        saveRunMetadata(argc, argv, date, runtime, external);
        installFatalSignals();
        atexit(exited);
        pruneOldRuns(root);
        fprintf(stderr, "DIAGNOSTICS ready pid=%d directory=%s\n", getpid(), directory.c_str());
    } catch (const std::exception &e) {
        fprintf(stderr, "DIAGNOSTICS unavailable: %s\n", e.what());
    }
}

extern "C" const char *ki_diagnostics_directory() {
    return directory.empty() ? nullptr : directory.c_str();
}

extern "C" FILE *ki_diagnostics_ai_log() {
    if (directory.empty()) {
        return nullptr;
    }
    if (!ai) {
        ai = fopen((directory + "/ai.log").c_str(), "w");
        if (ai) {
            setvbuf(ai, nullptr, _IOLBF, 0);
        }
    }
    return ai;
}

static void rotate(int fd, const char *name, off_t limit, FILE *stream) {
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size < limit) {
        return;
    }
    if (stream) {
        fflush(stream);
    }
    std::string path = directory + "/" + name;
    if (rename(path.c_str(), (path + ".previous").c_str())) {
        return;
    }
    int next = open(path.c_str(), O_CREAT | O_WRONLY | O_APPEND, 0600);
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

extern "C" void ki_diagnostics_maintain() {
    static unsigned calls;
    if (directory.empty() || ++calls % 60) {
        return;
    }
    rotate(events, "events.csv", 4 * 1024 * 1024, nullptr);
    if (ownsRuntime) {
        rotate(2, "runtime.log", 2 * 1024 * 1024, stderr);
    }
    if (ai) {
        rotate(fileno(ai), "ai.log", 8 * 1024 * 1024, ai);
    }
}

extern "C" void ki_diagnostics_event(const char *phase, const KiGame *g, const KiSession *s,
                                     const unsigned held[2], const unsigned edges[2], bool start,
                                     bool back, const KiArcadeAi *driver) {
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
        writeAll(events, line, n);
    }
}

extern "C" void ki_diagnostics_checkpoint(const KiGame *g, const KiSession *s) {
    if (directory.empty() || completed++ % 300) {
        return;
    }
    try {
        size_t n = ki_stage_save(g, nullptr, 0);
        if (!n || n > 8 * 1024 * 1024) {
            fprintf(stderr, "DIAGNOSTICS checkpoint_unavailable tick=%u bytes=%zu\n",
                    g->simulation.tick, n);
            return;
        }
        std::vector<uint8_t> data(n);
        if (ki_stage_save(g, data.data(), n) != n) {
            return;
        }
        char name[64];
        snprintf(name, sizeof name, "checkpoint-%08u.state", ++checkpointOrdinal);
        fs::path path = fs::path(directory) / name;
        if (!ki_sdl_write(path.c_str(), data.data(), data.size())) {
            return;
        }
        json context = {{"state", name},
                        {"state_sha256", picosha2::hash256_hex_string(data)},
                        {"event_sequence", sequence},
                        {"game_tick", g->simulation.tick},
                        {"session_tick", s->ticks},
                        {"session_phase", s->phase},
                        {"bout", s->bout},
                        {"stage", ki_stage_key()},
                        {"stage_rng", s->stage_rng},
                        {"session_rng", s->rng},
                        {"scope", "Game and imported stage state; host session, audio and AI "
                                  "driver are separate witnesses, not restorable here."}};
        saveJson(context, path.string() + ".json");
        saveJson(context, fs::path(directory) / "latest-checkpoint.json");
        if (checkpointOrdinal > 2) {
            char old[64];
            snprintf(old, sizeof old, "checkpoint-%08u.state", checkpointOrdinal - 2);
            fs::remove(fs::path(directory) / old);
            fs::remove(fs::path(directory) / (std::string(old) + ".json"));
        }
    } catch (const std::exception &e) {
        fprintf(stderr, "DIAGNOSTICS checkpoint_write_failed: %s\n", e.what());
    }
}

extern "C" void ki_diagnostics_clean_finish() {
    if (!directory.empty()) {
        saveJson({{"completed_ticks", completed},
                  {"last_event", sequence},
                  {"status", "finish reached"}},
                 fs::path(directory) / "finished.json");
    }
}
