#ifndef KI_ARCADE_AI_H
#define KI_ARCADE_AI_H
#include "core/ai/cpu_ai_native.h"
#include "core/ai/cpu_ai_frame.h"
#include "core/stages.h"
#include <stdio.h>

/* EXPERIMENTAL recovered strategy -> native combat. Fixed human TJ(original2)
 * versus Sabre(original8)/Boxing Gym or Glacius(original5)/stage3, level13, or
 * Spinal(original3)/Castle Rooftop, level50, Cinder(original7)/Desert Rooftop, level13, or
 * Eyedol(original11)/flat14, level50. Algorithms
 * and tables are recovered; match construction/native combat and deterministic
 * clock/seed are PROVISIONAL, not original Count/session/actor fidelity.
 * This external owner (including RNG and retained axes) must accompany any
 * Game checkpoint. init is only for a fresh reset, never a partial-tick retry.
 * No custom CPU or unsupported-read/action substitute is invoked. */
typedef struct {
    unsigned cpu_character, stage;
    uint8_t effective_level;
} KiArcadeAiConfig;

extern const KiArcadeAiConfig ki_arcade_ai_sabrewulf_config;
extern const KiArcadeAiConfig ki_arcade_ai_glacius_config;
extern const KiArcadeAiConfig ki_arcade_ai_spinal_config;
extern const KiArcadeAiConfig ki_arcade_ai_cinder_config;
extern const KiArcadeAiConfig ki_arcade_ai_eyedol_config;

/* Native Arcade supplies already-derived source difficulty at each reset.
 * Selection palettes and the CPU side mask come from the reset game. */
typedef struct {
    unsigned human_character, cpu_character, stage;
    KiCpuAiDifficultyState difficulty;
} KiArcadeAiBout;

typedef struct {
    KiArcadeAiConfig config; /* Copied fixed matchup; no borrowed lifetime. */
    uint32_t rng_state, experimental_count;
    unsigned draws, ticks, calls;
    uint32_t frame_clock;   /* 726C, once per bout update including READY and hit freeze. */
    uint8_t trail_ticks[2]; /* Fighter +E1 contact timers for shared RNG draws. */
    int32_t retained_distance, axis_x, axis_z;
    bool initialized, stopped;
    uint32_t source_pc, read_address;
    const char *stop_reason; /* Static diagnostic string, not serialized. */
    KiCpuAiEngineResult last_decision;
    uint8_t sampled[14], published[14];
    uint8_t before_BF, queued_BF, after_BF;
    unsigned native_action, frame;
    uint32_t script;
    FILE *trace; /* Borrowed; NULL init argument selects stderr. */
    KiCpuAiVmReadByte read_castle_rooftop_logical1;
    void *castle_rooftop_logical1_context; /* External input; restore/rebind separately. */
    KiPaletteRead64 read_hud74;
    void *hud74_context;             /* Optional Eyedol modeled phase; immutable borrow. */
    bool arcade_run, arcade_profile; /* Additive normal-Arcade path only. */
    unsigned arcade_human_character;
    uint8_t arcade_palette[2]; /* Actual post-selection native palette owners. */
    bool attract_profile;      /* Additive two-CPU demo. */
    bool arcade_human_on_right;
    uint8_t previous_result; /* 0340..0350 carries 6204 to DC29 for the next camera. */
    KiCpuAiEngineResult slot_decision[2];
    uint8_t slot_before_BF[2], slot_queued_BF[2], slot_after_BF[2];
    unsigned called_slots;
} KiArcadeAi;

/* Explicit external run reset. Per-bout initialization never reseeds this
 * provisional original-mix stream or its cumulative counters. Difficulty's
 * result adjustment is separately owned by the session and supplied below. */
void ki_arcade_ai_new_run(KiArcadeAi *, FILE *);
/* Live Arcade runs use the session's sampled seed. Zero keeps the diagnostic seed. */
void ki_arcade_ai_new_seeded_run(KiArcadeAi *, uint32_t seed, FILE *);

/* Requires a fresh Game tick0, regular human/all11 CPU identities, actual
 * admitted stage and mandatory checked original HUD74 reader. Resets source AI
 * projection/hints for the new native bout, copies supplied difficulty intact,
 * captures actual palettes, and preserves run RNG/Count/counters. No default
 * logical1, custom policy, original scheduling or complete roster acceptance. */
static inline bool ki_arcade_ai_stage_supported(unsigned stage) {
    return stage <= KI1_STAGE_DESERT_ROOFTOP ||
           (stage >= KI1_STAGE_TIGER_SHRINE && stage <= KI1_STAGE_INDUSTRIAL_WAREHOUSE) ||
           stage == KI1_STAGE_COLISEUM;
}

bool ki_arcade_ai_begin_bout(KiArcadeAi *, KiGame *, const KiArcadeAiBout *, KiPaletteRead64,
                             void *);
/* The selection owner supplies the two ports that entered the speed code. */
bool ki_arcade_ai_begin_selected_bout(KiArcadeAi *, KiGame *, const KiArcadeAiBout *,
                                      KiPaletteRead64, void *, uint8_t speed_ports);
/* Separate fresh demo owner, actual reset/scene/palettes, both regular fighters
 * and cpu_mask3 required. Shared provisional RNG/hints/output; each step calls
 * engines0 then1 before ONE native Game tick. Attract sound is suppressed per source f5e2/03e08;
 * the caller also suppresses its own stage/READY music. Caller owns demo lifecycle and source
 * pair/stage/level selection. Physical controls must remain neutral. */
bool ki_arcade_ai_attract_begin(KiArcadeAi *, KiGame *, unsigned p1, unsigned p2, unsigned stage,
                                uint8_t level, KiPaletteRead64, void *, FILE *);
/* Demo entry publishes progression 9 and enables both slots. The 0294 reset
 * clears the special actor but retains DC2E. Pass zero on cold boot. */
bool ki_arcade_ai_attract_operator(KiArcadeAi *, KiGame *, unsigned p1, unsigned p2, unsigned stage,
                                   uint8_t setting, uint8_t adjustment, KiPaletteRead64, void *,
                                   FILE *);

/* Caller supplies native reset Game with tick0/configured roster/stage0,3,6,8 or14.
 * Stage6/8 require actual projected reset/scene, not a changed flat-stage ID.
 * Only the five declared configs are admitted. Source reset projection and
 * configured hint initialization run once. Initial exact axis
 * publication is required; later close no-store retains THESE proved owners. */
bool ki_arcade_ai_init(KiArcadeAi *, KiGame *, FILE *);
bool ki_arcade_ai_init_config(KiArcadeAi *, KiGame *, const KiArcadeAiConfig *, FILE *);
const char *ki_arcade_ai_cpu_name(const KiArcadeAi *);
/* Optional explicit Castle Rooftop logical1 input. No default zero and no fallback to
 * the historical flat wrapper. Missing/false stops only if the engine reaches
 * address1. Caller qualifies the observed byte/phase and rebinds after reset. */
void ki_arcade_ai_bind_castle_rooftop_logical1(KiArcadeAi *, KiCpuAiVmReadByte, void *);
/* Generic explicit provider binding for the admitted stage6/8/14 profiles.
 * The Castle Rooftop spelling above remains a compatible alias; neither supplies data. */
void ki_arcade_ai_bind_projected_logical1(KiArcadeAi *, KiCpuAiVmReadByte, void *);
/* Optional Eyedol-only experimental post-HUD74 phase. Each native call runs
 * the existing checked row74 command before AI/input publication; its canonical
 * Game palette owner then supplies exact policy F29C/F368 logical1 reads.
 * This selects the source13C0 post-display boundary as a NATIVE phase model,
 * not original Count/display scheduling or palette-lifetime acceptance.
 * The immutable reader is borrowed, never retained by Game; restore/rebind it
 * together with this external experiment context. Partial failure latches and
 * requires restoring both pre-call owners; no retry/fallback. NULL unbinds,
 * restoring the unconfigured checked path. Other profiles reject unchanged. */
bool ki_arcade_ai_bind_hud74_phase(KiArcadeAi *, KiPaletteRead64, void *);

/* Between ticks of a live Arcade or attract bout. NULL output queries size.
 * Restore rebinds the HUD reader and trace, clears prior trace diagnostics,
 * and changes neither owner on failure. Session and presentation are external.
 * KAI2 includes the independent frame word. KAI1 did not store it.
 * A pending result uses KAI3 at the same size, preserving the side
 * that sets the camera on the next bout's first READY update.
 * Use only with trusted native checkpoints, like ki_game_load. */
size_t ki_arcade_ai_save(const KiArcadeAi *, const KiGame *, void *out, size_t capacity);
bool ki_arcade_ai_load(KiArcadeAi *, KiGame *, const void *, size_t, KiPaletteRead64, void *,
                       FILE *trace);

/* 56E0 is indexed by packed projection order, not particle slot.
 * One byte retains the two clip classes when a later point is rejected. */
typedef struct {
    uint8_t clip[32 + KI_PARTICLES];
} KiArcadeAiProjection;

/* At the next single-pass frame boundary. KAC1 wraps a complete KAI2/KAI3
 * checkpoint and its Count phase, including both timer endpoints. The
 * caller must restore the same timing model and immutable game assets.
 * KAC2 includes projection history when that array is populated. */
typedef struct {
    uint64_t frame, epoch;
    KiCpuAiTimerWindow timer;
    uint8_t flip;
    KiArcadeAiProjection projection;
} KiArcadeAiFrame;

size_t ki_arcade_ai_save_clocked(const KiArcadeAi *, const KiGame *, const KiArcadeAiFrame *,
                                 void *out, size_t capacity);
bool ki_arcade_ai_load_clocked(KiArcadeAi *, KiGame *, KiArcadeAiFrame *, const void *, size_t,
                               KiPaletteRead64, void *, FILE *trace);

/* Physical input uses KiTickInput native10-bit layout, including tap edges.
 * Canonical post-engine raw32 words/releases go to existing raw history once;
 * normal native combat consumes BF, not exact source actor/sound machinery.
 * Returns false with a latched diagnostic on invalid domain/engine/native VM
 * failure. Prior completed effects remain; no automatic retry/fallback.
 * Logical1 uses explicit inputs or the opt-in Eyedol post-HUD74 model; old
 * flat modes retain their disclosed historical binding. Original palette/Count
 * scheduling authority is not established by this experimental phase. */
bool ki_arcade_ai_step(KiArcadeAi *, KiGame *, const uint8_t *bank, const KiTickInput *,
                       KiSoundSink, void *sound_context);

/* One single-CPU session step, with an external cycle model. The caller
 * owns the timer phase across frames and checkpoints. Supply the 007E8
 * cycle, Count epoch and EBAC entry. After the decision, sample returns
 * absolute cycles for each actor RNG or damage Count read in execution
 * order. It returns zero for an unqualified path. engine reports only
 * the decision, while the session keeps the RNG after actor execution.
 * No timing is retained by pointer. Discard a failed partial tick. */
typedef struct {
    uint64_t frame, epoch, entry;
    uint64_t (*sample)(void *context, const KiCpuAiClock *engine, bool damage, unsigned victim,
                       unsigned range);
    void *context;
    KiCpuAiClock engine;
    /* Optional 13ED0 script 3 route. Caller retains the 1-based display
     * pass, repeats it for 13C0 and marks the following pass as doubled. */
    unsigned rooftop_pass;
    /* 13C0 repeats the actors without projection on all stages. */
    bool extra_update, double_step;
    /* Optional cycle planning from live state after pad publication and
     * before either fighter advances. READY has no engine return. Return
     * false to stop the session before any actor consumes a sample. */
    bool (*plan_actors)(void *context, const KiCpuAiClock *engine, const KiGame *game,
                        const uint8_t trail_ticks[2]);
    /* Optional observation of movement and effect work in execution order. */
    const KiActorWorkHooks *work;
    const struct KiCombatWorkHooks *combat_work;
} KiArcadeAiTiming;

/* All timed updates derive presses and releases from the previously
 * published pad words and input->held. A host edge alone is not a
 * separate cabinet sample. */
bool ki_arcade_ai_step_clocked(KiArcadeAi *, KiGame *, const uint8_t *bank, const KiTickInput *,
                               KiSoundSink, void *sound_context, KiArcadeAiTiming *);

/* Single-pass active fights. All offsets start at the CPU return. The
 * observer may be called repeatedly and must reset its private scratch
 * in begin. Only the settled pass publishes state, trace and sound. */
/* Work latency includes the 30 cycles through the handler Count read.
 * Only the foreground part can move the interrupted instruction past a draw. */
enum { KI_AI_CONTACT_LATENCY = 128, KI_AI_CONTACT_FOREGROUND = KI_AI_CONTACT_LATENCY - 30 };
/* A projectile can fill the particle pool, taking up to four reads per
 * allocation in addition to the ordinary actor and contact draws. */
enum { KI_AI_FRAME_SAMPLES = 32 + 4 * KI_PARTICLES, KI_AI_FRAME_SOUNDS = 64 };

typedef struct {
    unsigned count;
    /* Offset from the CPU return to a masked command that serviced
     * Compare before a later draw. Its cost is already in the offsets. */
    uint32_t serviced_sound;
    /* One-based damage sample following an unmasked contact interrupt.
     * The draw offsets include service, the foreground duration excludes it. */
    unsigned serviced_contact;
    uint32_t offsets[KI_AI_FRAME_SAMPLES];
    bool damage[KI_AI_FRAME_SAMPLES];
} KiArcadeAiSamples;

typedef struct {
    void *context;
    const KiActorWorkHooks *work;
    const struct KiCombatWorkHooks *combat;
    bool (*begin)(void *, const KiCpuAiClock *, const KiGame *, const uint8_t trails[2]);
    /* Without a dedicated observation buffer the sample list arrives cleared. */
    bool (*measure)(void *, const KiCpuAiClock *, const KiGame *, KiArcadeAiSamples *);
    bool (*finish)(void *, const KiGame *before, const KiGame *after,
                   KiArcadeAiProjection *projection, uint32_t *duration);
    unsigned max_delay;
    /* Optional separate scratch owned by measure, which then writes
     * the header and active entries without assuming an initial clear. */
    KiArcadeAiSamples *observation;
    /* Optional already observed actor prefix. A zero result retains
     * the tentative draw. The full pass must still verify every offset. */
    unsigned (*predict)(void *, const KiCpuAiClock *, unsigned);
    /* Optional proof of a single Compare sample in the background pass.
     * Zero means that the deadline could not be resolved exactly. */
    uint64_t (*background_sample)(void *, const KiGame *, uint64_t, KiCpuAiTimerWindow);
} KiArcadeAiModel;

/* Caller-owned, separate from the live game. Results valid on success only.
 * Use persistent storage outside the stack on memory-constrained targets. */
typedef struct {
    KiGame game;
    KiArcadeAi ai;
    KiCpuAiClock engine;
    KiArcadeAiSamples samples;
    KiCpuAiFrameAdvance next;
    KiSoundEvent sounds[KI_AI_FRAME_SOUNDS];
    unsigned attempts, sound_count;
    uint64_t gate;
} KiArcadeAiTrial;

/* Buffer a disposable trial's requests in actor order. Clear sound_count
 * before each attempt. A count above capacity invalidates the trial. */
void ki_arcade_ai_trial_sound(void *trial, const KiSoundEvent *);
bool ki_arcade_ai_publish_ready(KiArcadeAi *, KiGame *, KiSoundSink, void *,
                                const KiArcadeAiTrial *);

/* Resolve CPU and actor samples without publishing a frame. A rooftop
 * extra update retains the previous FRAME stamp and uses a later entry.
 * Only the trial game, AI, engine, samples and queued sounds are valid. */
bool ki_arcade_ai_fit_update(const KiArcadeAi *, const KiGame *, const uint8_t *,
                             const KiTickInput *, const KiArcadeAiFrame *, uint64_t entry,
                             KiProjectedOpening, const KiArcadeAiModel *, KiArcadeAiTrial *);

/* Call exactly once after accepting a fitted update and its timing.
 * The caller retains the corresponding clock and drawing history. */
void ki_arcade_ai_publish_update(KiArcadeAi *, KiGame *, const KiTickInput *, KiSoundSink, void *,
                                 const KiArcadeAiTrial *);

bool ki_arcade_ai_valid_phase(const KiArcadeAiFrame *);

/* Advance a disposable clock copy on success. State and sound stay in
 * trial until the provider has accepted all stage-specific work. */
bool ki_arcade_ai_plan_frame(const KiArcadeAi *, const KiGame *, const uint8_t *bank,
                             const KiTickInput *, KiArcadeAiFrame *, unsigned entry_offset,
                             const KiArcadeAiModel *, KiArcadeAiTrial *);

/* Flat bout transactions only. Unlike standalone trials, the four
 * projected scene buffers are undefined in scratch. Pair these functions
 * to preserve the original live buffers, including across restores. */
void ki_arcade_ai_copy_flat(KiGame *dst, const KiGame *src);
bool ki_arcade_ai_plan_flat_frame(const KiArcadeAi *s, const KiGame *g, const uint8_t *bank,
                                  const KiTickInput *in, KiArcadeAiFrame *frame,
                                  unsigned entry_offset, const KiArcadeAiModel *model,
                                  KiArcadeAiTrial *trial);
bool ki_arcade_ai_publish_flat(KiArcadeAi *, KiGame *, const KiTickInput *, KiSoundSink, void *,
                               const KiArcadeAiTrial *);

bool ki_arcade_ai_solve_frame(KiArcadeAi *, KiGame *, const uint8_t *bank, const KiTickInput *,
                              KiSoundSink, void *, KiArcadeAiFrame *, unsigned entry_offset,
                              const KiArcadeAiModel *, KiArcadeAiTrial *);

/* Session ticks outside the decision window. During READY the fighters
 * consume the shared idle and ambient draws even before AI can act.
 * The human pad feeds history. CPU and demo pads must stay neutral. */
bool ki_arcade_ai_step_inactive(KiArcadeAi *, KiGame *, const uint8_t *bank, const KiTickInput *,
                                KiSoundSink, void *sound_context);
/* Isolated neutral continuation: native combat/history advance once with
 * neutral controls and actual release edges, without AI, palette phase or AI
 * random draws. Input must be physically neutral. Existing engine counters and
 * last decision are retained. Same fixed-domain/latched-stop contract as step;
 * this is native session scheduling, not original scheduling acceptance. */
bool ki_arcade_ai_step_quiet(KiArcadeAi *, KiGame *, const uint8_t *bank, const KiTickInput *,
                             KiSoundSink, void *sound_context);

/* Enhanced PoC continuation: retain tick/world, source RNG and defeated opponent level.
 * Unsupported recovered inputs still stop explicitly, with no custom fallback. */
bool ki_arcade_ai_endurance(KiArcadeAi *, KiGame *, const KiArcadeAiBout *, KiPaletteRead64,
                            void *);

#endif
