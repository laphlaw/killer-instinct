#include "app_options.h"
#include "core/ai/cpu_ai_difficulty.h"
#include "platform/desktop/game/stage.h"
#include <stddef.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <strings.h>
#ifdef KI_SDL_HOST
#define KI_PATH(v) (v)
#define KI_EQUAL(v, text) (!strcmp((v), (text)))
#else
#define KI_PATH(v) @(v)
#define KI_EQUAL(v, text) [(v) isEqual:@text]
#endif

static int parseCharacter(const char *name) {
    if (!strcasecmp(name, "combo") || !strcasecmp(name, "tj")) {
        return 0;
    }
    if (!strcasecmp(name, "fulgore")) {
        return 1;
    }
    if (!strcasecmp(name, "sabrewulf")) {
        return 2;
    }
    if (!strcasecmp(name, "jago")) {
        return 3;
    }
    if (!strcasecmp(name, "orchid")) {
        return 4;
    }
    if (!strcasecmp(name, "thunder")) {
        return 5;
    }
    if (!strcasecmp(name, "glacius")) {
        return 6;
    }
    if (!strcasecmp(name, "cinder")) {
        return 7;
    }
    if (!strcasecmp(name, "riptor")) {
        return 8;
    }
    if (!strcasecmp(name, "spinal")) {
        return 9;
    }
    if (!strcasecmp(name, "eyedol")) {
        return 10;
    }
    return -1;
}

/* Validate combinations in the historical order: diagnostics and reference labels
 * are observable CLI behavior, including on rejected invocations. */
static int validate_options(KiAppOptions *options) {
    if (options->presentationPreset && !KI_EQUAL(options->presentationPreset, "original") &&
        !KI_EQUAL(options->presentationPreset, "remastered") &&
        !KI_EQUAL(options->presentationPreset, "remix") &&
        !KI_EQUAL(options->presentationPreset, "enhanced")) {
        fprintf(
            stderr,
            "--presentation requires original or remastered (enhanced/remix aliases accepted)\n");
        return 2;
    }
    if (options->presentationUi && options->headless) {
        fprintf(stderr, "--presentation-ui requires a window\n");
        return 2;
    }
    options->sessionEnabled =
        options->arcadeRequested ||
        (!options->labRequested && !options->headless && !options->windowTest && !options->replay &&
         !options->demo && !options->loadState);
    if (options->sessionEnabled && !options->headless && !options->windowTest && !options->replay &&
        !options->versusRequested) {
        options->cabinet = true;
    }
    if (options->arcadeDifficultySet &&
        (!options->arcadeRequested || options->versusRequested || options->bossPreview >= 0 ||
         options->labRequested || options->endingPreview)) {
        fprintf(stderr, "--arcade-difficulty requires Arcade or attract mode\n");
        return 2;
    }
    if ((options->cabinetPrice || options->cabinetFree) && !options->cabinet) {
        fprintf(stderr, "--cabinet-price requires --cabinet\n");
        return 2;
    }
    if (options->cabinet && (!options->sessionEnabled || options->versusRequested)) {
        fprintf(stderr, "--cabinet requires ordinary Arcade session flow\n");
        return 2;
    }
    if (options->attractRequested &&
        (options->versusRequested || options->endingPreview || options->bossPreview >= 0)) {
        fprintf(stderr, "--attract requires arcade boot without versus or media previews\n");
        return 2;
    }
    if (options->endingPreview &&
        (!options->sessionEnabled || (!options->headless && !options->windowTest) ||
         options->versusRequested)) {
        fprintf(stderr, "--ending-preview requires an arcade test\n");
        return 2;
    }
    if (options->bossPreview >= 0 &&
        (options->endingPreview || !options->sessionEnabled ||
         (!options->headless && !options->windowTest) || options->versusRequested ||
         options->selectedCharacters[0] >= 10)) {
        fprintf(stderr, "--boss-preview requires an arcade test, regular --p1 fighter, and no "
                        "ending preview\n");
        return 2;
    }
    if (options->labCpuMaskSet && (options->sessionEnabled || options->loadState)) {
        fprintf(stderr, "--cpu-mask requires a lab reset without --load-state\n");
        return 2;
    }
    if (options->sessionEnabled &&
        ((options->labRequested) || options->demo || options->loadState || options->saveState ||
         options->idleChoices || options->particleReference)) {
        fprintf(stderr, "Session mode cannot use lab/state/reference options\n");
        return 2;
    }
    if ((options->headless || options->windowTest) && !options->limit && !options->stageCheck) {
        fprintf(stderr, "Test modes require --ticks N\n");
        return 2;
    }
    if (!options->renderEvery || (!options->headless && options->renderEvery != 1)) {
        fprintf(stderr, "--render-every requires headless mode and N >= 1\n");
        return 2;
    }
    if (options->particleReference &&
        (!options->replay || (!options->headless && !options->windowTest))) {
        fprintf(stderr, "--particle-random requires a test replay\n");
        return 2;
    }
    if (options->particleReference) {
        fprintf(stderr,
                "REFERENCE: recorded particle RNG outputs supplied; not input-only acceptance\n");
    }
    if (options->idleChoices &&
        (!options->replay || (!options->headless && !options->windowTest))) {
        fprintf(stderr, "--idle-choices requires a test replay\n");
        return 2;
    }
    if (options->idleChoices) {
        fprintf(stderr,
                "REFERENCE: recorded idle RNG choices supplied; not input-only acceptance\n");
    }
    if (options->demo && options->replay) {
        fprintf(stderr, "Choose demo or replay\n");
        return 2;
    }
    return 0;
}

/* Options that switch something on. Some also start Arcade. */
static const struct {
    const char *name;
    size_t field;
    bool arcade;
} flagOptions[] = {
    {"--mute", offsetof(KiAppOptions, mute), false},
    {"--presentation-ui", offsetof(KiAppOptions, presentationUi), false},
    {"--arcade", offsetof(KiAppOptions, arcadeRequested), true},
    {"--attract", offsetof(KiAppOptions, attractRequested), true},
    {"--cabinet", offsetof(KiAppOptions, cabinet), false},
    {"--versus", offsetof(KiAppOptions, versusRequested), true},
    {"--ending-preview", offsetof(KiAppOptions, endingPreview), true},
    /* Deprecated spelling of --arcade. */
    {"--original-ai-arcade", offsetof(KiAppOptions, arcadeRequested), true},
    {"--lab", offsetof(KiAppOptions, labRequested), false},
    {"--headless", offsetof(KiAppOptions, headless), false},
    {"--window-test", offsetof(KiAppOptions, windowTest), false},
    {"--demo", offsetof(KiAppOptions, demo), false},
    {"--stage-check", offsetof(KiAppOptions, stageCheck), false},
};

/* Options that write a trace file, with the header some of them start with. */
static const struct {
    const char *name, *error;
    size_t field;
    void (*header)(FILE *stream);
} traceOptions[] = {
    {"--announcer-trace", "announcer trace", offsetof(KiAppOptions, traces.announcer),
     ki_app_trace_announcer_header},
    {"--session-trace", "session trace", offsetof(KiAppOptions, traces.session),
     ki_app_trace_session_header},
    {"--scene-trace", "scene trace", offsetof(KiAppOptions, traces.scene),
     ki_app_trace_scene_header},
    {"--state-trace", "state trace", offsetof(KiAppOptions, traces.state), NULL},
    {"--core-state-trace", "core state trace", offsetof(KiAppOptions, traces.core_state), NULL},
    {"--particle-trace", "particle trace", offsetof(KiAppOptions, traces.particle),
     ki_app_trace_particle_header},
    {"--projectile-trace", "projectile trace", offsetof(KiAppOptions, traces.projectile),
     ki_app_trace_projectile_header},
    {"--trace", "trace", offsetof(KiAppOptions, traces.game), NULL},
};

/* Each parser returns 0 when it applied the option, 2 for an error, and -1 when
 * the option is not one of its own. */
static int parseFlagOption(KiAppOptions *options, const char *name) {
    if (!strcmp(name, "--no-diagnostics")) {
        return 0; /* Early host diagnostics already consumed this option. */
    }
    for (size_t i = 0; i < sizeof flagOptions / sizeof *flagOptions; ++i) {
        if (!strcmp(name, flagOptions[i].name)) {
            *(bool *)((char *)options + flagOptions[i].field) = true;
            if (flagOptions[i].arcade) {
                options->arcadeRequested = true;
            }
            return 0;
        }
    }
    return -1;
}

static int parseTraceOption(KiAppOptions *options, const char *name, const char *value) {
    for (size_t i = 0; i < sizeof traceOptions / sizeof *traceOptions; ++i) {
        if (!strcmp(name, traceOptions[i].name)) {
            FILE **trace = (FILE **)((char *)options + traceOptions[i].field);
            *trace = fopen(value, "w");
            if (!*trace) {
                perror(traceOptions[i].error);
                return 2;
            }
            if (traceOptions[i].header) {
                traceOptions[i].header(*trace);
            }
            return 0;
        }
    }
    return -1;
}

static int parsePathOption(KiAppOptions *options, const char *name, const char *value) {
    if (!strcmp(name, "--presentation")) {
        options->presentationPreset = KI_PATH(value);
    } else if (!strcmp(name, "--viewport")) {
        options->viewport = KI_PATH(value);
    } else if (!strcmp(name, "--stages")) {
        options->stages = KI_PATH(value);
    } else if (!strcmp(name, "--gameplay")) {
        options->gameplay = KI_PATH(value);
    } else if (!strcmp(name, "--audio-wav")) {
        options->audioWave = value;
    } else if (!strcmp(name, "--audio-trace")) {
        options->audioLog = value;
    } else if (!strcmp(name, "--assets")) {
        options->assets = KI_PATH(value);
    } else if (!strcmp(name, "--records-file")) {
        options->recordsFile = KI_PATH(value);
    } else if (!strcmp(name, "--save-state")) {
        options->saveState = KI_PATH(value);
    } else if (!strcmp(name, "--load-state")) {
        options->loadState = KI_PATH(value);
    } else if (!strcmp(name, "--checkpoint")) {
        options->checkpoint = value;
    } else if (!strcmp(name, "--snapshot")) {
        options->snapshot = KI_PATH(value);
    } else {
        return -1;
    }
    return 0;
}

static int parseStageSeed(KiAppOptions *options, const char *value) {
    char *end = NULL;
    errno = 0;
    unsigned long seed = strtoul(value, &end, 0);
    if (errno || !*value || *end || *value == '-' || !seed || seed > UINT32_MAX) {
        fprintf(stderr, "--stage-seed requires a nonzero 32-bit seed\n");
        return 2;
    }
    options->stageSeed = (uint32_t)seed;
    options->stageSeedSet = true;
    return 0;
}

static int parseStage(KiAppOptions *options, const char *name) {
    int index = ki_stage_index(name);
    if (index < 0) {
        fprintf(stderr, "Unknown stage: %s\n", name);
        return 2;
    }
    options->stage = (unsigned)index;
    options->opponentStages = false;
    return 0;
}

static int parseCpuMask(KiAppOptions *options, const char *value) {
    char *end;
    unsigned long mask = strtoul(value, &end, 10);
    if (!*value || *end || mask > 3) {
        fprintf(stderr, "Invalid CPU mask (0..3)\n");
        return 2;
    }
    options->labCpuMask = (unsigned)mask;
    options->labCpuMaskSet = true;
    return 0;
}

static int parseNumberOption(KiAppOptions *options, const char *name, const char *value) {
    if (!strcmp(name, "--boss-preview")) {
        options->bossPreview = atoi(value);
        if (options->bossPreview < 0 || options->bossPreview > 1) {
            return 2;
        }
        options->arcadeRequested = true;
    } else if (!strcmp(name, "--stage-seed")) {
        return parseStageSeed(options, value);
    } else if (!strcmp(name, "--stage")) {
        return parseStage(options, value);
    } else if (!strcmp(name, "--p1") || !strcmp(name, "--p2")) {
        unsigned p = name[3] == '2';
        int ch = parseCharacter(value);
        if (ch < 0) {
            fprintf(stderr, "Unknown fighter: %s\n", value);
            return 2;
        }
        options->selectedCharacters[p] = ch;
    } else if (!strcmp(name, "--cpu-mask")) {
        return parseCpuMask(options, value);
    } else if (!strcmp(name, "--ticks")) {
        options->limit = (unsigned)strtoul(value, NULL, 10);
    } else if (!strcmp(name, "--cabinet-price")) {
        if (strcmp(value, "0") && strcmp(value, "1") && strcmp(value, "2")) {
            fprintf(stderr, "--cabinet-price requires 0 (free play), 1 or 2 credits\n");
            return 2;
        }
        options->cabinetPrice = (unsigned)(value[0] - '0');
        options->cabinetFree = options->cabinetPrice == 0;
    } else if (!strcmp(name, "--arcade-difficulty")) {
        if (value[0] < '0' || value[0] >= '0' + KI_ARCADE_DIFFICULTY_COUNT || value[1]) {
            fprintf(stderr, "--arcade-difficulty requires 0..4 (Medium is 2)\n");
            return 2;
        }
        options->arcadeDifficulty = (unsigned)(value[0] - '0');
        options->arcadeDifficultySet = true;
    } else if (!strcmp(name, "--render-every")) {
        options->renderEvery = (unsigned)strtoul(value, NULL, 10);
    } else {
        return -1;
    }
    return 0;
}

static int loadParticleRandom(KiAppOptions *options, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        perror("particle random");
        return 2;
    }
    options->particleReference = true;
    unsigned tick, value;
    int n;
    while ((n = fscanf(f, "%u %u", &tick, &value)) == 2) {
        if (value > 255) {
            fprintf(stderr, "Invalid particle random byte\n");
            return 2;
        }
        unsigned count = options->particleRandomCount + 1;
        unsigned *t = realloc(options->particleRandomTicks, count * sizeof(unsigned)),
                 *b = realloc(options->particleRandomBytes, count * sizeof(unsigned));
        if (!t || !b) {
            fprintf(stderr, "Particle random allocation failed\n");
            return 2;
        }
        options->particleRandomTicks = t;
        options->particleRandomBytes = b;
        options->particleRandomTicks[options->particleRandomCount] = tick;
        options->particleRandomBytes[options->particleRandomCount++] = value;
    }
    fclose(f);
    if (n != EOF) {
        fprintf(stderr, "Malformed particle random stream\n");
        return 2;
    }
    return 0;
}

static int parseInputOption(KiAppOptions *options, const char *name, const char *value) {
    if (!strcmp(name, "--ai-trace") || !strcmp(name, "--original-ai-trace")) {
        options->aiTracePath = KI_PATH(value);
        options->aiTrace = fopen(KI_CPATH(options->aiTracePath), "w");
        if (!options->aiTrace) {
            perror("original AI trace");
            return 2;
        }
        setvbuf(options->aiTrace, NULL, _IOLBF, 0);
    } else if (!strcmp(name, "--replay")) {
        options->replay = fopen(value, "r");
        if (!options->replay) {
            perror("replay");
            return 2;
        }
    } else if (!strcmp(name, "--idle-choices")) {
        options->idleChoices = fopen(value, "r");
        if (!options->idleChoices) {
            perror("idle choices");
            return 2;
        }
    } else if (!strcmp(name, "--particle-random")) {
        return loadParticleRandom(options, value);
    } else {
        return -1;
    }
    return 0;
}

static int parseValueOption(KiAppOptions *options, const char *name, const char *value) {
    if (!strcmp(name, "--diagnostics-dir")) {
        return 0; /* Early host diagnostics owns the per-run root. */
    }
    int status = parseTraceOption(options, name, value);
    if (status < 0) {
        status = parsePathOption(options, name, value);
    }
    if (status < 0) {
        status = parseNumberOption(options, name, value);
    }
    if (status < 0) {
        status = parseInputOption(options, name, value);
    }
    return status;
}

static void printUsage(const char *program) {
    fprintf(stderr,
            "Usage: %s [--assets DIR] [--presentation original|remastered] "
            "[--presentation-ui] [--viewport original-4:3|flat-16:9-poc] [--stages ki1|ki2|random] "
            "[--gameplay original|enhanced] "
            "[--mute] [--audio-wav "
            "FILE] [--audio-trace "
            "CSV] [--announcer-trace CSV] [--p1 "
            "combo|fulgore|sabrewulf|jago|orchid|thunder|glacius|cinder|riptor|spinal|eyedol] "
            "[--p2 "
            "combo|fulgore|sabrewulf|jago|orchid|thunder|glacius|cinder|riptor|spinal|eyedol] "
            "[--headless|--window-test] [--arcade|--versus|--lab|--attract] [--ai-trace FILE] "
            "[--session-trace CSV] "
            "[--diagnostics-dir DIR|--no-diagnostics] [--stage-seed N] [--ticks N] "
            "[--demo|--replay FILE] [--trace CSV] [--snapshot PNG] [--stage "
            "glacius|castle|gym|temple|statue|factory|lava|catwalk|ruins|skull|street|reactor|"
            "canyon|stage9|stage8|stage7|stage6|ki2-0|ki2-1|ki2-3|ki2-4|ki2-5|ki2-6|ki2-7|ki2-"
            "8|ki2-9|ki2-10|ki2-11|ki2-12|ki2-15] [--stage-check] [--save-state FILE] "
            "[--load-state FILE] [--checkpoint DIR] [--state-trace CSV] [--core-state-trace CSV] "
            "[--cabinet [--cabinet-price 0|1|2]] [--arcade-difficulty 0..4] [--render-every "
            "N] [--cpu-mask 0..3 (lab "
            "only)] [--idle-choices FILE] [--projectile-trace CSV] [--particle-trace CSV] "
            "[--particle-random FILE]\n",
            program);
}

int ki_app_options_parse(KiAppOptions *options, int argc, const char **argv) {
    *options = (KiAppOptions){
        .selectedCharacters = {0, 1}, .renderEvery = 1, .opponentStages = true, .bossPreview = -1};
    for (int i = 1; i < argc; ++i) {
        int status = parseFlagOption(options, argv[i]);
        if (status < 0 && i + 1 < argc) {
            status = parseValueOption(options, argv[i], argv[i + 1]);
            if (status >= 0) {
                ++i;
            }
        }
        if (status < 0) {
            printUsage(argv[0]);
            return 2;
        }
        if (status) {
            return status;
        }
    }
    return validate_options(options);
}
