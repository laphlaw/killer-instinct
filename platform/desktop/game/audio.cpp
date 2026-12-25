/* Routes desktop sound cues, mixes output, and selects music and voice packs. */
#include "audio.h"
#include "core/simulation/simulation.h"
#include "music_track.h"
#include "combo_presentation.h"
#include <random>
#include "DCSDecoderNative.h"
#include "build/generated/audio_data.h"
#include "audio_device.h"
#include "platform/desktop/ki2/ki2_stages.h"
#include "platform/pause_cue.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>
#include <array>
#include <map>
#include <string>

/* Main thread owns decoding, commands and PCM capture. AudioQueue only consumes
 * the SPSC ring. Device timing can never run game code or alter game state. */
static DCSDecoder::MinHost host;
static std::unique_ptr<DCSDecoderNative> decoder;
static DCSDecoder::MinHost pauseHost;
static std::unique_ptr<DCSDecoderNative> pauseDecoder;
static unsigned pauseCueSamples;
static std::vector<uint8_t> roms[8];
/* Optional KI2 stages retain their own DCS programs and loops. The KI1 board
 * continues decoding combat/voices; only its music stem is masked. */
static DCSDecoder::MinHost ki2Host;
static std::unique_ptr<DCSDecoderNative> ki2Decoder;
static std::vector<uint8_t> ki2Bank;
static std::map<std::string, std::array<unsigned, 4>> ki2StageCommands;
static const std::array<unsigned, 4> *ki2Commands;
static unsigned ki2SceneryCommands[20];
static bool deviceOpen;
static constexpr unsigned CAP = 16384, BUFFER = 512;
static constexpr unsigned PLAYBACK_RESERVE = BUFFER * 6;
static int16_t ring[CAP];
static std::atomic<unsigned> written{0}, readAt{0}, underruns{0}, firstUnderrunSample{0};
static unsigned overflows, events, missing, sourceSilent;
static uint32_t rng = 0x41554449;
static double fraction;
static uint64_t samples;
static FILE *wave, *trace;
static bool running, paused, failed;
static uint8_t stageMusic[4];
static unsigned cabinetVolume = 255;
static std::shared_ptr<KiMusicTrack> selectionMusic, creditsMusic, humiliationMusic;
static bool creditsContext, humiliationContext;
static bool musicRemix, selectionContext, stageContext;
static std::map<std::string, std::array<std::shared_ptr<KiMusicTrack>, 4>> stageTracks;

struct LoadedTrack {
    std::string path;
    uint32_t first, last;
    double gain;
    std::shared_ptr<KiMusicTrack> track;
};

static std::vector<LoadedTrack> loadedStageTracks;

struct MusicPack {
    std::shared_ptr<KiMusicTrack> selection, credits, humiliation;
    std::map<std::string, std::array<std::shared_ptr<KiMusicTrack>, 4>> stages;
};

static std::map<std::string, MusicPack> musicPacks;
static std::string selectedPack;
/* A pack recording the sound test plays, whatever pack the game uses. */
static std::shared_ptr<KiMusicTrack> previewTrack;
using VoicePack = std::map<std::string, std::vector<std::shared_ptr<KiMusicTrack>>>;
static std::map<std::string, VoicePack> voicePacks;
static std::string selectedVoicePack = "original";
static std::shared_ptr<KiMusicTrack> activeVoice;
static constexpr unsigned OriginalUltraSamples = 431 * 240;
static unsigned ultraVoiceSamples = OriginalUltraSamples;

unsigned ki_audio_ultra_voice_ticks(void) {
    return static_cast<unsigned>(ultraVoiceSamples * KI_ARCADE_HZ / 31250.0 + 0.9999);
}

/* User-requested 2025 narration, isolated to original attract scene83's cue.
 * Older external asset folders may omit it and retain the original ROM cue. */
static std::shared_ptr<KiMusicTrack> ultra64Voice;
static bool enhancedAttract;

void ki_audio_enhanced_attract(bool enabled) {
    enhancedAttract = enabled;
    if (!enabled && ultra64Voice) {
        ultra64Voice->stop();
    }
}

static const KiAnnouncerState *announcerContext;
static std::mt19937 voiceRng;
static bool breakerBurst;
static unsigned lastBreakerTick;

void ki_audio_announcer_context(const KiAnnouncerState *state) {
    announcerContext = state;
}

void ki_audio_voice_seed(uint32_t seed) {
    voiceRng.seed(seed);
}

bool ki_audio_load_pack_voice(const char *pack, const char *cue, const char *path, double gain) {
    if (!pack || !cue || !strcmp(pack, "original")) {
        return false;
    }
    bool supported = false;
    for (unsigned i = 0; i < KI_COMBO_NONE; ++i) {
        if (!strcmp(cue, ki_combo_cue((KiComboRating)i))) {
            supported = true;
        }
    }
    if (!supported) {
        return false;
    }
    auto track = std::make_shared<KiMusicTrack>();
    if (!track->load(path, 0, 0, gain)) {
        return false;
    }
    voicePacks[pack][cue].push_back(track);
    return true;
}

bool ki_audio_load_pack_breaker_voice(const char *pack, const char *path, double gain) {
    return ki_audio_load_pack_voice(pack, "voice.announcer.combo-breaker", path, gain);
}

bool ki_audio_select_voice_pack(const char *pack) {
    if (!pack || (strcmp(pack, "original") && voicePacks.find(pack) == voicePacks.end())) {
        return false;
    }
    if (selectedVoicePack == pack) {
        return true;
    }
    if (activeVoice) {
        activeVoice->stop();
    }
    activeVoice.reset();
    selectedVoicePack = pack;
    return true;
}

static std::vector<std::shared_ptr<KiMusicTrack>> *voiceVariants(const char *cue) {
    auto pack = voicePacks.find(selectedVoicePack);
    if (!cue || pack == voicePacks.end()) {
        return nullptr;
    }
    auto variants = pack->second.find(cue);
    return variants == pack->second.end() || variants->second.empty() ? nullptr : &variants->second;
}

static void startVoice(const char *cue, std::vector<std::shared_ptr<KiMusicTrack>> &variants,
                       unsigned tick) {
    if (activeVoice) {
        activeVoice->stop();
    }
    unsigned index =
        std::uniform_int_distribution<unsigned>(0, (unsigned)variants.size() - 1)(voiceRng);
    activeVoice = variants[index];
    activeVoice->start();
    fprintf(stderr, "MAC_VOICE tick=%u cue=%s action=start variant=%u choices=%zu\n", tick, cue,
            index, variants.size());
}

static std::string stageKey;
static int stageSlot = -1;
/* Command14 (initials and continue) loops on channel3 until the next channel3
 * track. Command9 fades it and stops it about two seconds later, under its own
 * music; a stage command sent before then replaces command9 and the loop stays. */
static constexpr unsigned InitialsLoopCommand = 14;
static bool initialsLoop;
static std::shared_ptr<KiMusicTrack> stageTrack;
/* A replaced end part plays out after the fight, as the original end sting does. */
static std::shared_ptr<KiMusicTrack> stageTail;

static bool creditsOverride() {
    return musicRemix && creditsContext && creditsMusic != nullptr;
}

static bool selectionOverride() {
    return musicRemix && selectionContext && selectionMusic != nullptr;
}

static bool stageOverride() {
    return musicRemix && !selectionContext && stageContext && stageTrack != nullptr;
}

/* Command4 plays only during a humiliation; its replacement outranks the stage. */
static bool humiliationOverride() {
    return musicRemix && humiliationContext && humiliationMusic != nullptr && !selectionContext &&
           !creditsContext;
}

static bool ki2StageActive() {
    return ki2Commands && stageContext && !selectionContext && !creditsContext;
}

/* Any other replacement music, a stop or a new stage ends the tail. */
static bool stageTailActive() {
    return musicRemix && stageTail && stageTail->active() && !creditsOverride() &&
           !humiliationOverride() && !selectionOverride() && !stageOverride();
}

static void endStageTail() {
    if (stageTail) {
        stageTail->stop();
        stageTail.reset();
    }
}

static bool ki2StageAudible() {
    return ki2StageActive() && !stageOverride() && !humiliationOverride();
}

/* Original credits77/78 use music channels0 and1 (78 schedules percussion on1).
 * Keep both programs decoding, but omit both stems only during replaced credits. */
static void musicMask() {
    if (decoder) {
        const bool replaced =
            selectionOverride() || stageOverride() || humiliationOverride() || ki2StageActive();
        uint8_t mask = creditsOverride() ? 0xFC : replaced || stageTailActive() ? 0xFE : 0xFF;
        /* Replacement music would leave the initials loop exposed: command9 only
         * fades it, and a stage command that follows quickly never stops it. */
        if ((replaced || creditsOverride()) && initialsLoop) {
            mask &= ~0x08;
        }
        decoder->SetAudibleChannels(mask);
    }
}

static constexpr size_t KI2_AUDIO_HEADER = 20 + 13 * 10 + 80, AUDIO_ROM_SIZE = 524288;

static bool bootDecoder(DCSDecoderNative &target) {
    if (target.CheckROMs() != 1) {
        return false;
    }
    target.SetDefaultVolume(210);
    target.HardBoot();
    target.SoftBoot();
    return target.IsRunning();
}

static bool startKi2Decoder() {
    ki2Decoder = std::make_unique<DCSDecoderNative>(&ki2Host);
    for (unsigned i = 0; i < 8; ++i) {
        ki2Decoder->AddROM(i + 2, ki2Bank.data() + KI2_AUDIO_HEADER + i * AUDIO_ROM_SIZE,
                           AUDIO_ROM_SIZE);
    }
    return bootDecoder(*ki2Decoder);
}

static bool loadKi2Audio(const char *assets) {
    std::ifstream file(std::string(assets) + "/ki2/stage-audio.bin", std::ios::binary);
    if (!file) {
        return true; /* Older KI1-only bundles remain valid. */
    }
    ki2Bank.assign(std::istreambuf_iterator<char>(file), {});
    auto u16 = [](const uint8_t *p) { return unsigned(p[0]) | (unsigned(p[1]) << 8); };
    auto u32 = [](const uint8_t *p) {
        return unsigned(p[0]) | (unsigned(p[1]) << 8) | (unsigned(p[2]) << 16) |
               (unsigned(p[3]) << 24);
    };
    if (ki2Bank.size() != KI2_AUDIO_HEADER + 8 * AUDIO_ROM_SIZE ||
        memcmp(ki2Bank.data(), "KI2AUD2\0", 8) || u32(ki2Bank.data() + 8) != 13 ||
        u32(ki2Bank.data() + 12) != 8 || u32(ki2Bank.data() + 16) != AUDIO_ROM_SIZE) {
        return false;
    }
    const unsigned slots[] = {KI2_STAGE_CASTLE,  KI2_STAGE_JUNGLE, KI2_STAGE_SPACESHIP,
                              KI2_STAGE_MUSEUM,  KI2_STAGE_BRIDGE, KI2_STAGE_STONEHENGE,
                              KI2_STAGE_SHIP,    KI2_STAGE_STREET, KI2_STAGE_DUNGEON,
                              KI2_STAGE_HELIPAD, KI2_STAGE_DOJO,   KI2_STAGE_SKY_STAGE,
                              KI2_STAGE_DOCK};
    for (unsigned i = 0; i < 13; ++i) {
        const uint8_t *p = ki2Bank.data() + 20 + i * 10;
        if (u16(p) != slots[i]) {
            return false;
        }
        std::array<unsigned, 4> commands;
        for (unsigned j = 0; j < 4; ++j) {
            commands[j] = u16(p + 2 + j * 2);
            if (commands[j] <= 6000 || commands[j] > 6046) {
                return false;
            }
        }
        ki2StageCommands["ki2-" + std::to_string(slots[i])] = commands;
    }
    for (unsigned i = 1; i < 20; ++i) {
        ki2SceneryCommands[i] = 4000 + u16(ki2Bank.data() + 150 + i * 4);
    }
    if (!startKi2Decoder()) {
        return false;
    }
    for (const auto &row : ki2StageCommands) {
        for (unsigned command : row.second) {
            DCSDecoder::TrackInfo info;
            if (!ki2Decoder->GetTrackInfo(command, info) || info.type != 1) {
                return false;
            }
        }
    }
    return true;
}

static void ki2StageRoute(unsigned slot, unsigned tick) {
    if (!ki2StageActive()) {
        return;
    }
    if (!ki2Decoder) {
        failed = true;
        fprintf(stderr, "KI2 stage audio bank missing\n");
        return;
    }
    unsigned command = (*ki2Commands)[slot];
    ki2Decoder->WriteDataPort(command >> 8);
    ki2Decoder->WriteDataPort(command & 255);
    fprintf(stderr, "MAC_KI2_MUSIC tick=%u stage=%s slot=%u command=%u\n", tick, stageKey.c_str(),
            slot, command);
}

static void selectionRoute(bool restart) {
    musicMask();
    if (selectionOverride()) {
        if (restart) {
            selectionMusic->start();
        }
    } else if (selectionMusic) {
        selectionMusic->stop();
    }
}

bool ki_audio_load_selection_music(const char *path, uint32_t first, uint32_t last, double gain) {
    auto track = std::make_shared<KiMusicTrack>();
    if (!track->load(path, first, last, gain)) {
        return false;
    }
    selectionMusic = track;
    return true;
}

static std::shared_ptr<KiMusicTrack> loadTrack(const char *path, uint32_t first, uint32_t last,
                                               double gain) {
    if (!path) {
        return nullptr;
    }
    for (const auto &cached : loadedStageTracks) {
        if (cached.path == path && cached.first == first && cached.last == last &&
            cached.gain == gain) {
            return cached.track;
        }
    }
    auto track = std::make_shared<KiMusicTrack>();
    if (!track->load(path, first, last, gain)) {
        return nullptr;
    }
    loadedStageTracks.push_back({path, first, last, gain, track});
    return track;
}

bool ki_audio_load_stage_music(const char *stage, unsigned slot, const char *path, uint32_t first,
                               uint32_t last, double gain) {
    if (!stage || slot > 3) {
        return false;
    }
    auto track = loadTrack(path, first, last, gain);
    if (!track) {
        return false;
    }
    stageTracks[stage][slot] = track;
    return true;
}

bool ki_audio_load_pack_music(const char *pack, const char *stage, unsigned slot, const char *path,
                              uint32_t first, uint32_t last, double gain) {
    if (!pack || slot > 3) {
        return false;
    }
    auto track = loadTrack(path, first, last, gain);
    if (!track) {
        return false;
    }
    if (stage) {
        musicPacks[pack].stages[stage][slot] = track;
    } else {
        musicPacks[pack].selection = track;
    }
    return true;
}

bool ki_audio_load_pack_credits_music(const char *pack, const char *path, uint32_t first,
                                      uint32_t last, double gain) {
    if (!pack) {
        return false;
    }
    auto track = loadTrack(path, first, last, gain);
    if (!track) {
        return false;
    }
    musicPacks[pack].credits = track;
    return true;
}

bool ki_audio_load_pack_humiliation_music(const char *pack, const char *path, uint32_t first,
                                          uint32_t last, double gain) {
    if (!pack) {
        return false;
    }
    auto track = loadTrack(path, first, last, gain);
    if (!track) {
        return false;
    }
    musicPacks[pack].humiliation = track;
    return true;
}

/* The arcade starts the humiliation music with command4 and leaves it looping on
 * the music channel until another music command, a stop or a scene change. */
static constexpr unsigned HumiliationCommand = 4;

static void humiliationRoute(bool active, unsigned tick) {
    if (active == humiliationContext) {
        return;
    }
    humiliationContext = active;
    if (humiliationMusic) {
        if (humiliationOverride()) {
            humiliationMusic->start();
        } else {
            humiliationMusic->stop();
        }
    }
    musicMask();
    if (musicRemix) {
        fprintf(stderr, "MAC_REMIX_MUSIC tick=%u cue=music.humiliation action=%s\n", tick,
                active ? (humiliationOverride() ? "start" : "fallback") : "stop");
    }
}

void ki_audio_credits_context(bool active, unsigned tick) {
    if (active == creditsContext) {
        return;
    }
    humiliationRoute(false, tick);
    creditsContext = active;
    if (creditsMusic) {
        if (creditsOverride()) {
            creditsMusic->start();
        } else {
            creditsMusic->stop();
        }
    }
    musicMask();
    if (musicRemix) {
        fprintf(stderr, "MAC_REMIX_MUSIC tick=%u cue=music.credits action=%s\n", tick,
                active ? (creditsOverride() ? "start" : "fallback") : "stop");
    }
}

bool ki_audio_select_music_pack(const char *pack) {
    std::string next = pack ? pack : "original";
    if (next == selectedPack) {
        return true;
    }
    auto found = musicPacks.find(next);
    if (next != "original" && found == musicPacks.end()) {
        return false;
    }
    if (selectionMusic) {
        selectionMusic->stop();
    }
    if (creditsMusic) {
        creditsMusic->stop();
    }
    if (humiliationMusic) {
        humiliationMusic->stop();
    }
    if (stageTrack) {
        stageTrack->stop();
    }
    endStageTail();
    selectionMusic.reset();
    creditsMusic.reset();
    humiliationMusic.reset();
    stageTrack.reset();
    stageTracks.clear();
    selectedPack = next;
    musicRemix = next != "original";
    if (musicRemix) {
        selectionMusic = found->second.selection;
        creditsMusic = found->second.credits;
        humiliationMusic = found->second.humiliation;
        stageTracks = found->second.stages;
        auto stage = stageTracks.find(stageKey);
        if (stage != stageTracks.end() && stageSlot >= 0) {
            stageTrack = stage->second[stageSlot];
        }
    }
    selectionRoute(true);
    if (creditsOverride()) {
        creditsMusic->start();
    }
    if (humiliationOverride()) {
        humiliationMusic->start();
    }
    if (stageOverride()) {
        stageTrack->start();
    }
    musicMask();
    return true;
}

static std::shared_ptr<KiMusicTrack> packCue(const char *pack, const char *cue) {
    auto found = pack && cue ? musicPacks.find(pack) : musicPacks.end();
    if (found == musicPacks.end()) {
        return nullptr;
    }
    const std::string name = cue, stage = "music.stage.";
    if (name == "music.selection") {
        return found->second.selection;
    }
    if (name == "music.credits") {
        return found->second.credits;
    }
    if (name == "music.humiliation") {
        return found->second.humiliation;
    }
    const size_t slot = name.rfind(".slot");
    if (name.compare(0, stage.size(), stage) || slot == std::string::npos || slot <= stage.size() ||
        slot + 6 != name.size() || name.back() < '0' || name.back() > '3') {
        return nullptr;
    }
    auto tracks = found->second.stages.find(name.substr(stage.size(), slot - stage.size()));
    return tracks == found->second.stages.end() ? nullptr : tracks->second[name.back() - '0'];
}

bool ki_audio_has_pack_cue(const char *pack, const char *cue) {
    return packCue(pack, cue) != nullptr;
}

bool ki_audio_preview_pack_cue(const char *pack, const char *cue) {
    ki_audio_stop_preview();
    previewTrack = packCue(pack, cue);
    if (!previewTrack) {
        return false;
    }
    previewTrack->start();
    return true;
}

void ki_audio_stop_preview(void) {
    if (previewTrack) {
        previewTrack->stop();
        previewTrack.reset();
    }
}

void ki_audio_use_music_pack(bool enabled) {
    bool next =
        enabled && (selectionMusic || creditsMusic || humiliationMusic || !stageTracks.empty());
    if (next == musicRemix) {
        return;
    }
    musicRemix = next;
    selectionRoute(true);
    if (creditsMusic) {
        if (creditsOverride()) {
            creditsMusic->start();
        } else {
            creditsMusic->stop();
        }
    }
    if (humiliationMusic) {
        if (humiliationOverride()) {
            humiliationMusic->start();
        } else {
            humiliationMusic->stop();
        }
        musicMask();
    }
    if (stageTrack) {
        if (stageOverride()) {
            stageTrack->start();
        } else {
            stageTrack->stop();
        }
    }
}

void ki_audio_selection_context(bool active, unsigned tick) {
    if (active == selectionContext) {
        return;
    }
    humiliationRoute(false, tick);
    selectionContext = active;
    selectionRoute(true);
    if (musicRemix) {
        fprintf(stderr, "MAC_REMIX_MUSIC tick=%u cue=music.selection action=%s channel_mask=%u\n",
                tick, active ? (selectionOverride() ? "start" : "fallback") : "stop",
                selectionOverride() || stageOverride() ? 254 : 255);
    }
}

void ki_audio_stage_context(const char *key, bool active, unsigned tick) {
    std::string next = key ? key : "";
    if (active == stageContext && next == stageKey) {
        return;
    }
    humiliationRoute(false, tick);
    endStageTail();
    if (stageTrack) {
        const bool tail = !active && stageSlot == 3 && stageOverride() && stageTrack->active();
        if (tail) {
            stageTail = stageTrack;
        } else {
            stageTrack->stop();
        }
        if (stageOverride()) {
            fprintf(stderr, "MAC_REMIX_MUSIC tick=%u cue=music.stage.%s.slot%d action=%s\n", tick,
                    stageKey.c_str(), stageSlot, tail ? "finish" : "stop");
        }
    }
    stageContext = active;
    stageKey = next;
    stageSlot = -1;
    stageTrack.reset();
    musicMask();
    auto original = ki2StageCommands.find(stageKey);
    ki2Commands = original == ki2StageCommands.end() ? nullptr : &original->second;
    if (decoder && active && stageKey.compare(0, 4, "ki2-") == 0 && !ki2Commands) {
        failed = true;
        fprintf(stderr, "KI2 stage audio mapping missing: %s\n", stageKey.c_str());
    }
    if (ki2Decoder) {
        ki2Decoder->SoftBoot();
    }
    musicMask();
}

static void stageRoute(unsigned slot, unsigned tick) {
    if (!stageContext || selectionContext) {
        return;
    }
    endStageTail();
    if (stageTrack) {
        stageTrack->stop();
    }
    stageSlot = slot;
    stageTrack.reset();
    auto found = stageTracks.find(stageKey);
    if (found != stageTracks.end()) {
        stageTrack = found->second[slot];
    }
    if (stageOverride()) {
        stageTrack->start();
    }
    ki2StageRoute(slot, tick);
    musicMask();
    if (musicRemix) {
        fprintf(stderr, "MAC_REMIX_MUSIC tick=%u cue=music.stage.%s.slot%u action=%s\n", tick,
                stageKey.c_str(), slot, stageOverride() ? "start" : "fallback");
    }
}

/* A coin must remain audible while the host waits for Start in a faded demo.
 * Retail exits that demo on credit; this host deliberately retains paid Start.
 * Decode the exact ROM cue at normal cabinet gain, outside the media fade. */
static std::vector<int16_t> coinCue;
static size_t coinCueAt;

static bool prepareCoinCue() {
    if (!coinCue.empty()) {
        return true;
    }
    DCSDecoder::MinHost cueHost;
    DCSDecoderNative cue(&cueHost);
    for (unsigned i = 0; i < 8; ++i) {
        cue.AddROM(i + 2, roms[i].data(), roms[i].size());
    }
    if (cue.CheckROMs() != 1) {
        return false;
    }
    cue.SetDefaultVolume(210);
    cue.HardBoot();
    cue.SoftBoot();
    DCSDecoder::TrackInfo info;
    if (!cue.IsRunning() || !cue.GetTrackInfo(3453, info) || info.looping || !info.time) {
        return false;
    }
    cue.WriteDataPort(3453 >> 8);
    cue.WriteDataPort(3453 & 255);
    /* Two decoder frames include the command-queue/output-buffer latency. */
    unsigned count = (info.time + 2) * 240;
    coinCue.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        coinCue.push_back(cue.GetNextSample());
    }
    coinCueAt = coinCue.size();
    return cue.IsRunning();
}

static void pull_samples(int16_t *out, unsigned requested) {
    unsigned r = readAt.load(std::memory_order_relaxed),
             w = written.load(std::memory_order_acquire);
    unsigned count = w - r;
    for (unsigned i = 0; i < requested; ++i) {
        out[i] = i < count ? ring[(r + i) % CAP] : 0;
    }
    readAt.store(r + (count < requested ? count : requested), std::memory_order_release);
    if (count < requested && underruns.fetch_add(1) == 0) {
        firstUnderrunSample.store(w);
    }
}

static void resetPlayback() {
    if (deviceOpen) {
        ki_audio_device_reset();
    }
    running = false;
    written = 0;
    readAt = 0;
}

static void startPlayback(unsigned queued) {
    /* The device starts with three buffers. Leave three more available for
     * render stalls without changing decoder or command timing. */
    if (deviceOpen && !running && !paused && queued >= PLAYBACK_RESERVE) {
        if (!ki_audio_device_start()) {
            failed = true;
        } else {
            running = true;
        }
    }
}

static void send(unsigned cmd) {
    decoder->WriteDataPort(cmd >> 8);
    decoder->WriteDataPort(cmd & 255);
}

static void wavHeader() {
    if (!wave) {
        return;
    }
    uint32_t size = static_cast<uint32_t>(samples * 2), riff = size + 36, fmt = 16, rate = 31250,
             bytes = 62500;
    uint16_t pcm = 1, mono = 1, align = 2, bits = 16;
    rewind(wave);
    fwrite("RIFF", 4, 1, wave);
    fwrite(&riff, 4, 1, wave);
    fwrite("WAVEfmt ", 8, 1, wave);
    fwrite(&fmt, 4, 1, wave);
    fwrite(&pcm, 2, 1, wave);
    fwrite(&mono, 2, 1, wave);
    fwrite(&rate, 4, 1, wave);
    fwrite(&bytes, 4, 1, wave);
    fwrite(&align, 2, 1, wave);
    fwrite(&bits, 2, 1, wave);
    fwrite("data", 4, 1, wave);
    fwrite(&size, 4, 1, wave);
}

bool ki_audio_init(const char *assets, bool device, const char *wav, const char *log) {
    voiceRng.seed(std::random_device{}());
    decoder = std::make_unique<DCSDecoderNative>(&host);
    const int chips[] = {10, 11, 12, 13, 33, 34, 35, 36};
    for (unsigned i = 0; i < 8; ++i) {
        std::string path = std::string(assets) + "/audio/u" + std::to_string(chips[i]) + "-l1";
        std::ifstream f(path, std::ios::binary);
        roms[i].assign(std::istreambuf_iterator<char>(f), {});
        if (roms[i].size() != 0x80000) {
            fprintf(stderr, "Audio ROM missing/invalid: %s\n", path.c_str());
            decoder.reset();
            return false;
        }
        decoder->AddROM(i + 2, roms[i].data(), roms[i].size());
    }
    if (decoder->CheckROMs() != 1) {
        fprintf(stderr, "Audio ROM checksum failed\n");
        decoder.reset();
        return false;
    }
    /* Audition volume is deliberately moderate; cabinet/user gain is not gameplay. */
    decoder->SetDefaultVolume(210);
    decoder->HardBoot();
    decoder->SoftBoot();
    if (!decoder->IsRunning()) {
        fprintf(stderr, "Audio decode error: %s\n", decoder->GetErrorMessage().c_str());
        decoder.reset();
        return false;
    }
    if (!loadKi2Audio(assets)) {
        fprintf(stderr, "KI2 stage audio bank invalid\n");
        decoder.reset();
        ki2Decoder.reset();
        return false;
    }
    ultra64Voice.reset();
    std::string ultra64Path = std::string(assets) + "/audio/ultra64-2025.wav";
    if (std::ifstream(ultra64Path, std::ios::binary).good()) {
        ultra64Voice = std::make_shared<KiMusicTrack>();
        if (!ultra64Voice->load(ultra64Path.c_str(), 0, 0, 0)) {
            fprintf(stderr, "Ultra64 narration invalid: %s\n", ultra64Path.c_str());
            return false;
        }
    }
    if (wav) {
        wave = fopen(wav, "wb");
        if (!wave) {
            perror("audio wav");
            return false;
        }
        wavHeader();
    }
    if (log) {
        trace = fopen(log, "w");
        if (!trace) {
            perror("audio trace");
            return false;
        }
        fprintf(trace, "tick,source,character,side,direct,value,command,choices\n");
    }
    if (device) {
        if (!ki_audio_device_open(pull_samples, BUFFER)) {
            return false;
        }
        deviceOpen = true;
        paused = false;
    }
    fprintf(stderr, "MAC_AUDIO native_dcs=1 sample_rate=31250 device=%d\n", device);
    return true;
}

void ki_audio_reset(const uint8_t stage_music[4], bool selection) {
    if (!decoder) {
        return;
    }
    /* Stage changes under the menu reset gameplay audio only. */
    if (!pauseDecoder) {
        resetPlayback();
    }
    fraction = 0;
    rng = 0x41554449;
    breakerBurst = false;
    if (activeVoice) {
        activeVoice->stop();
    }
    if (ultra64Voice) {
        ultra64Voice->stop();
    }
    memcpy(stageMusic, stage_music, sizeof(stageMusic));
    unsigned command = selection ? 9 : stageMusic[0];
    decoder->SoftBoot();
    initialsLoop = false;
    cabinetVolume = 255;
    send(command);
    if (ki2Decoder) {
        ki2Decoder->SetMasterVolume(210);
        ki2Decoder->SoftBoot();
    }
    humiliationRoute(false, 0);
    selectionContext = false;
    creditsContext = false;
    if (creditsMusic) {
        creditsMusic->stop();
    }
    if (stageTrack) {
        stageTrack->stop();
    }
    stageTrack.reset();
    endStageTail();
    stageSlot = -1;
    if (!selection) {
        stageRoute(0, 0);
    }
    selectionRoute(false);
    if (trace) {
        fprintf(trace, "0,%08x,0,0,1,%u,%u,1\n", selection ? 0x88022e6c : 0x880007e4, command,
                command);
    }
}

void ki_audio_cabinet_volume(unsigned level) {
    if (level > 255) {
        level = 255;
    }
    if (!decoder || level == cabinetVolume) {
        return;
    }
    cabinetVolume = level;
    decoder->SetMasterVolume((210 * level + 127) / 255);
    if (ki2Decoder) {
        ki2Decoder->SetMasterVolume((210 * level + 127) / 255);
    }
}

void ki_audio_stage_music(const uint8_t stage_music[4], unsigned tick) {
    memcpy(stageMusic, stage_music, sizeof(stageMusic));
    KiSoundEvent e = {};
    e.tick = tick;
    e.source = 0x880007e4;
    e.direct = 1;
    e.value = stageMusic[0];
    ki_audio_event(nullptr, &e);
}

void ki_audio_fight_music(bool low_life, unsigned tick) {
    unsigned slot = low_life ? 1 : 0;
    if (!decoder || !stageContext || selectionContext || stageSlot == (int)slot) {
        return;
    }
    KiSoundEvent event = {};
    event.tick = tick;
    event.source = 0x454e4400u | slot;
    event.direct = 1;
    event.value = stageMusic[slot];
    ki_audio_event(nullptr, &event);
}

/* A KI2 scenery sound goes straight to the KI2 decoder. */
static void ki2SceneryEvent(const KiSoundEvent *e) {
    if (!ki2StageActive() || !ki2Decoder || !e->value || e->value >= 20) {
        return;
    }
    unsigned command = ki2SceneryCommands[e->value];
    ki2Decoder->WriteDataPort(command >> 8);
    ki2Decoder->WriteDataPort(command & 255);
    ++events;
    fprintf(stderr, "MAC_KI2_SCENERY_SOUND tick=%u stage=%s selector=%u command=%u\n", e->tick,
            stageKey.c_str(), e->value, command);
    if (trace) {
        fprintf(trace, "%u,%08x,%u,%u,1,%u,%u,1\n", e->tick, e->source, e->character, e->side,
                e->value, command);
    }
}

/* A character selector picks one of its entry's weighted commands. False when
 * the selector has no entry. */
static bool characterCommand(const KiSoundEvent *e, unsigned *command, unsigned *count) {
    if (!e->value || e->character >= sizeof(ki_audio_ranges) / sizeof(*ki_audio_ranges)) {
        return false;
    }
    auto range = ki_audio_ranges[e->character];
    const KiAudioEntry *entry = nullptr;
    for (unsigned i = range.start; i < range.start + range.count; ++i) {
        if (ki_audio_entries[i].selector == e->value) {
            entry = &ki_audio_entries[i];
            break;
        }
    }
    if (!entry) {
        /* Original03d98–03da4 returns at the table terminator for these rooted
         * projectile contact callers. Eyedol and Sabre selector9 reach their
         * terminators without a DCS write; do not invent a sound or RNG draw.
         * Keep all other unknown selector diagnostics unchanged. */
        if ((e->character == KI_CHARACTER_EYEDOL || e->character == KI_CHARACTER_SABREWULF) &&
            e->source == 0x8800a69c && e->value == 9) {
            ++sourceSilent;
            fprintf(stderr,
                    "MAC_AUDIO_SOURCE_SILENT tick=%u source=%08x character=%u side=%u "
                    "selector=%u\n",
                    e->tick, e->source, e->character, e->side, e->value);
            return false;
        }
        ++missing;
        fprintf(stderr, "MAC_AUDIO_MISSING tick=%u source=%08x character=%u side=%u selector=%u\n",
                e->tick, e->source, e->character, e->side, e->value);
        return false;
    }
    /* Original CP0 timing is unrecovered (D03). Retain exact weighted choices,
     * but use a separate reproducible audio stream, including count-one draws. */
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    *count = entry->count;
    *command = ki_audio_commands[entry->offset + rng % *count] + e->side * 2000;
    return true;
}

/* Plays a command: a combo voice, the Ultra 64 voice, the coin cue or a DCS
 * command. False when the coin cue cannot be decoded. */
static bool deliverCommand(const KiSoundEvent *e, unsigned command) {
    /* Original B760 repeats5358 six times, eight ticks apart. A complete replacement
     * phrase plays once per burst. Preserve events/RNG and all other ROM commands. */
    bool breaker = e->direct && e->source == 0x8800b760 && command == 5358;
    bool newBreaker = breaker && (!breakerBurst || unsigned(e->tick - lastBreakerTick) > 8);
    if (breaker) {
        breakerBurst = true;
        lastBreakerTick = e->tick;
    }
    const char *voiceCue = breaker ? ki_combo_cue(KI_COMBO_BREAKER) : nullptr;
    if (!breaker && e->direct && e->source == 0x8800b760) {
        if (announcerContext && e->side < 2) {
            voiceCue = ki_combo_cue(ki_combo_rating(announcerContext->count[e->side],
                                                    announcerContext->ultra_mode != 0));
        } else if (command == 5354) {
            voiceCue = ki_combo_cue(KI_COMBO_ULTRA);
        } else if (command == 5524) {
            voiceCue = ki_combo_cue(KI_COMBO_ULTIMATE);
        }
    }
    auto variants = voiceVariants(voiceCue);
    if (enhancedAttract && ultra64Voice && e->direct && e->source == 0x88029f48 &&
        command == 5432) {
        ultra64Voice->start();
        fprintf(stderr, "MAC_ULTRA64_VOICE tick=%u cue=5432 action=start\n", e->tick);
    } else if (variants) {
        if (!breaker || newBreaker) {
            startVoice(voiceCue, *variants, e->tick);
        }
    } else if (e->direct && e->source == 0x88026bc0 && command == 3453 && cabinetVolume < 255) {
        if (!prepareCoinCue()) {
            failed = true;
            fprintf(stderr, "Audio coin cue decode failed\n");
            return false;
        }
        coinCueAt = 0;
    } else {
        if (e->direct && e->source == 0x88026bc0 && command == 3453) {
            coinCueAt = coinCue.size();
        }
        send(command);
    }
    if (e->direct && e->source == 0x8800b760 && command == 5354) {
        if (variants && activeVoice) {
            ultraVoiceSamples = static_cast<unsigned>(activeVoice->sampleCount());
        } else {
            DCSDecoder::TrackInfo info;
            ultraVoiceSamples = decoder->GetTrackInfo(5354, info) && !info.looping && info.time
                                    ? info.time * 240
                                    : OriginalUltraSamples;
        }
    }
    return true;
}

/* Direct commands also route the stage music. */
static void routeDirect(const KiSoundEvent *e, unsigned command) {
    if ((e->source & 0xfffffffeu) == 0x454e4400u) {
        stageRoute(e->source & 1u, e->tick);
    } else if (e->source == 0x880007e4) {
        stageRoute(0, e->tick);
    } else if (e->source == 0x880029f0) {
        stageRoute(1, e->tick);
    } else if (e->source == 0x88006fa4 || e->source == 0x8800abd0) {
        stageRoute(3, e->tick);
    } else if (!command && (stageTrack || stageTail)) {
        if (stageTrack) {
            stageTrack->stop();
        }
        stageTrack.reset();
        endStageTail();
        stageSlot = -1;
        musicMask();
    }
    if (!command && ki2StageActive() && ki2Decoder) {
        ki2Decoder->SoftBoot();
    }
}

void ki_audio_event(void *, const KiSoundEvent *e) {
    if (!decoder || failed) {
        return;
    }
    unsigned command = e->value, count = 1;
    if (e->direct && e->source == 0x88005b68) {
        ki2SceneryEvent(e);
        return;
    }

    /* The shared core's Mountain Temple cues are placeholders for the original stage
     * quartet. Remap only these proven source callers; other direct sounds retain
     * their exact values. Trace records both the core value and delivered command. */
    if (e->direct && e->source == 0x880029f0) {
        command = stageMusic[1];
    }
    if (e->direct && (e->source == 0x88006fa4 || e->source == 0x8800abd0)) {
        command = stageMusic[3];
    }
    if (!e->direct) {
        if (!characterCommand(e, &command, &count)) {
            return;
        }
    }
    /* 03e08 suppresses high commands; B760 explicitly bypasses via event0. */
    if (command >= 4000 && e->suppression) {
        return;
    }
    if (e->direct && !command) {
        if (activeVoice) {
            activeVoice->stop();
        }
        if (ultra64Voice) {
            ultra64Voice->stop();
        }
        breakerBurst = false;
    }
    if (!deliverCommand(e, command)) {
        return;
    }
    ++events;
    if (e->direct) {
        routeDirect(e, command);
    }
    if (command == InitialsLoopCommand || initialsLoop) {
        DCSDecoder::TrackInfo info;
        initialsLoop = command == InitialsLoopCommand ||
                       !(!command || (decoder->GetTrackInfo(command, info) && info.channel == 3));
        musicMask();
    }
    if (command == HumiliationCommand) {
        humiliationRoute(true, e->tick);
    } else if (humiliationContext) {
        /* Any other music-channel track, or a stop, replaces command4 in the decoder. */
        DCSDecoder::TrackInfo info;
        if (!command || (decoder->GetTrackInfo(command, info) && info.channel == 0)) {
            humiliationRoute(false, e->tick);
        }
    }
    if (trace) {
        fprintf(trace, "%u,%08x,%u,%u,%u,%u,%u,%u\n", e->tick, e->source, e->character, e->side,
                e->direct, e->value, command, count);
    }
}

void ki_audio_tick() {
    if (!decoder || failed) {
        return;
    }
    const bool playGameplay = deviceOpen && !paused && !pauseDecoder;
    if (stageTail && !stageTailActive()) {
        endStageTail();
        musicMask();
    }
    fraction += 31250.0 / KI_ARCADE_HZ;
    unsigned n = static_cast<unsigned>(fraction);
    fraction -= n;
    unsigned w = written.load(std::memory_order_relaxed),
             r = readAt.load(std::memory_order_acquire);
    for (unsigned i = 0; i < n; ++i) {
        int value = decoder->GetNextSample();
        if (creditsOverride()) {
            value += creditsMusic->next(cabinetVolume);
        } else if (humiliationOverride()) {
            value += humiliationMusic->next(cabinetVolume);
        } else if (selectionOverride()) {
            value += selectionMusic->next(cabinetVolume);
        } else if (stageOverride()) {
            value += stageTrack->next(cabinetVolume);
        } else if (stageTailActive()) {
            value += stageTail->next(cabinetVolume);
        }
        if (ki2StageActive() && ki2Decoder) {
            int sample = ki2Decoder->GetNextSample();
            if (ki2StageAudible()) {
                value += sample;
            }
        }
        if (previewTrack) {
            value += previewTrack->next(cabinetVolume);
        }
        if (coinCueAt < coinCue.size()) {
            value += coinCue[coinCueAt++];
        }
        if (activeVoice) {
            value += activeVoice->next(cabinetVolume);
        }
        if (ultra64Voice) {
            value += ultra64Voice->next(cabinetVolume);
        }
        int16_t mixed = value > 32767 ? 32767 : value < -32768 ? -32768 : value;
        if (wave && fwrite(&mixed, 2, 1, wave) != 1) {
            failed = true;
        }
        if (playGameplay) {
            if (w - r < CAP) {
                ring[w++ % CAP] = mixed;
            } else {
                ++overflows;
            }
        }
    }
    samples += n;
    written.store(w, std::memory_order_release);
    if (!decoder->IsRunning()) {
        fprintf(stderr, "Audio decoder stopped: %s\n", decoder->GetErrorMessage().c_str());
        failed = true;
    }
    if (ki2Decoder && !ki2Decoder->IsRunning()) {
        fprintf(stderr, "KI2 decoder stopped: %s\n", ki2Decoder->GetErrorMessage().c_str());
        failed = true;
    }
    if (playGameplay) {
        startPlayback(w - r);
    }
}

void ki_audio_pause(bool value) {
    if (!deviceOpen || paused == value) {
        return;
    }
    paused = value;
    if (running) {
        ki_audio_device_pause(value);
    }
}

void ki_audio_begin_pause_cue() {
    if (!deviceOpen || !decoder || pauseDecoder || failed) {
        return;
    }
    constexpr unsigned initialsCommand = 14;
    auto cue = std::make_unique<DCSDecoderNative>(&pauseHost);
    for (unsigned i = 0; i < 8; ++i) {
        cue->AddROM(i + 2, roms[i].data(), roms[i].size());
    }
    if (cue->CheckROMs() != 1) {
        fprintf(stderr, "Pause cue ROM checksum failed\n");
        return;
    }
    cue->SetDefaultVolume(210);
    cue->HardBoot();
    cue->SoftBoot();
    DCSDecoder::TrackInfo track;
    if (!cue->IsRunning() || !cue->GetTrackInfo(initialsCommand, track) || !track.looping ||
        !track.time) {
        fprintf(stderr, "Missing looping Enter Initials pause cue\n");
        return;
    }
    cue->WriteDataPort(initialsCommand >> 8);
    cue->WriteDataPort(initialsCommand & 255);
    resetPlayback();
    pauseCueSamples = 0;
    pauseDecoder = std::move(cue);
}

void ki_audio_service_pause_cue() {
    if (!pauseDecoder || failed) {
        return;
    }
    /* Refill from device consumption. Queue silence once the cue has faded. */
    constexpr unsigned rate = 31250;
    constexpr unsigned end = ki_pause_cue_length(rate);
    unsigned w = written.load(std::memory_order_relaxed),
             r = readAt.load(std::memory_order_acquire);
    while (w - r < PLAYBACK_RESERVE) {
        int16_t sample = 0;
        if (pauseCueSamples < end) {
            sample = ki_pause_cue_sample(pauseDecoder->GetNextSample(), pauseCueSamples, rate);
            ++pauseCueSamples;
        }
        ring[w % CAP] = sample;
        ++w;
    }
    if (!pauseDecoder->IsRunning()) {
        fprintf(stderr, "Pause cue decoder stopped: %s\n", pauseDecoder->GetErrorMessage().c_str());
        failed = true;
        ki_audio_pause(true);
        return;
    }
    written.store(w, std::memory_order_release);
    ki_audio_pause(false);
    startPlayback(w - r);
}

void ki_audio_end_pause_cue() {
    if (!pauseDecoder) {
        return;
    }
    resetPlayback();
    pauseDecoder.reset();
}

void ki_audio_flush() {
    if (!decoder) {
        return;
    }
    pauseDecoder.reset();
    /* SoftBoot alone retains channel tracks and decoder history. */
    decoder = std::make_unique<DCSDecoderNative>(&host);
    for (unsigned i = 0; i < 8; ++i) {
        decoder->AddROM(i + 2, roms[i].data(), roms[i].size());
    }
    if (!bootDecoder(*decoder) || (ki2Decoder && !startKi2Decoder())) {
        resetPlayback();
        fprintf(stderr, "Audio decoder restart failed\n");
        failed = true;
        return;
    }
    coinCueAt = coinCue.size();
    const uint8_t silence[4] = {};
    ki_audio_reset(silence, false);
}

void ki_audio_finish() {
    if (!decoder) {
        return;
    }
    if (deviceOpen) {
        ki_audio_device_close();
        deviceOpen = false;
    }
    if (wave) {
        wavHeader();
        fclose(wave);
        wave = nullptr;
    }
    if (trace) {
        fclose(trace);
        trace = nullptr;
    }
    fprintf(stderr,
            "MAC_AUDIO_RESULT samples=%llu events=%u missing_selectors=%u underruns=%u "
            "overflows=%u error=%d source_silent=%u\n",
            (unsigned long long)samples, events, missing, underruns.load(), overflows, failed,
            sourceSilent);
    if (underruns.load()) {
        fprintf(
            stderr,
            "MAC_AUDIO_UNDERRUN first_sample_since_reset=%u approximate_tick_since_reset=%.2f\n",
            firstUnderrunSample.load(), firstUnderrunSample.load() * KI_ARCADE_HZ / 31250.0);
    }
    decoder.reset();
    pauseDecoder.reset();
    ultra64Voice.reset();
    enhancedAttract = false;
    ki2Commands = nullptr;
    ki2Decoder.reset();
    ki2StageCommands.clear();
    ki2Bank.clear();
}
