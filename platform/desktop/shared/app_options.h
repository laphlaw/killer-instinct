#ifndef KI_APP_OPTIONS_H
#define KI_APP_OPTIONS_H
#ifdef KI_SDL_HOST
typedef const char *KiAppPath;
#define KI_CPATH(v) (v)
#else
#import <Foundation/Foundation.h>
typedef NSString *KiAppPath;
#define KI_CPATH(v) ((v).fileSystemRepresentation)
#endif
#include "platform/desktop/game/app_trace.h"

typedef struct {
    KiAppPath assets, saveState, loadState, snapshot, recordsFile;
    const char *checkpoint; /* Developer checkpoint directory, or NULL. */
    KiAppPath presentationPreset, viewport, stages, gameplay;
    bool presentationUi;
    uint32_t stageSeed;
    unsigned arcadeDifficulty;
    bool arcadeDifficultySet;
    bool stageSeedSet;
    unsigned selectedCharacters[2], labCpuMask, limit, renderEvery, stage;
    bool labCpuMaskSet, demo, headless, windowTest, sessionEnabled, opponentStages;
    bool stageCheck, mute, arcadeRequested, versusRequested, labRequested, endingPreview;
    bool attractRequested, cabinet, cabinetFree;
    unsigned cabinetPrice;
    FILE *aiTrace;
    KiAppPath aiTracePath;
    int bossPreview;
    const char *audioWave, *audioLog;
    KiAppTraceFiles traces;
    FILE *replay, *idleChoices;
    unsigned *particleRandomTicks, *particleRandomBytes;
    unsigned particleRandomCount, particleRandomIndex;
    bool particleReference;
} KiAppOptions;

/* Parse in argument order, including diagnostic file creation. Returns 0 or CLI error 2.
 * The app owns open streams after success; paths live through main's autorelease pool. */
int ki_app_options_parse(KiAppOptions *options, int argc, const char **argv);
#endif
