#include "ultra64_voice.h"
#include "audio.h"
#include "audio_handoff_trace.h"
#include <libdragon.h>
#include <stdlib.h>

enum { VOICE_SAMPLES = 99880 };

static unsigned voice_address, voice_position;
static int16_t *output_buffer;

static int16_t clip_sample(int sample) {
    return sample < -32768 ? -32768 : sample > 32767 ? 32767 : sample;
}

/* The shot starts 21 ticks in. Allow about 100 ms for the queued DAC
 * buffers so the last sweep lands as the rim closes on picture 156. */
typedef struct {
    uint16_t ms, hz, level;
    int8_t pan;
} EtchPoint;

static const EtchPoint etch[] = {
    /* Hold a low electrical buzz as the letters come into view. */
    {0, 220, 0, -16},
    {45, 220, 590, -16},
    {680, 216, 530, -13},
    {1545, 213, 485, -4},
    {2085, 210, 470, 2},
    {2575, 209, 460, 10},
    {3490, 208, 435, 20},
    /* Follow the two passes around the rim, then cut the power. */
    {3655, 208, 450, 24},
    {4010, 208, 480, -3},
    {4305, 208, 420, -25},
    {4610, 207, 435, 4},
    {4740, 207, 385, 18},
    {4810, 205, 135, 18},
    {4900, 203, 45, 18},
    {5020, 201, 0, 18},
};

typedef struct {
    int last, older;
} Resonator;

/* Two-pole resonator with Q8 feedback coefficients for the 15.625 kHz DAC. */
static int resonate(Resonator *r, int noise, int first, int second) {
    const int y = (noise * 18 + first * r->last - second * r->older) >> 8;
    r->older = r->last;
    r->last = y;
    return y;
}

typedef struct {
    unsigned rate, next, position;
    uint32_t phase, hum, noise;
    Resonator body, edge;
} Laser;

static Laser laser;

/* Parabolic sine approximation, one cycle per 32-bit phase wrap. */
static int laser_wave(uint32_t phase) {
    const int x = (int16_t)(phase >> 16);
    return x * (32768 - abs(x)) >> 13;
}

static void mix_laser(int16_t *output, unsigned count) {
    while (count && laser.next) {
        const EtchPoint *a = &etch[laser.next - 1], *b = a + 1;
        const unsigned begin = a->ms * laser.rate / 1000;
        const unsigned end = b->ms * laser.rate / 1000;
        const int span = end - begin, offset = laser.position - begin;
        /* Phase increment per Hz for the pitch glide. Level is 16.16. */
        const int step = UINT32_MAX / laser.rate;
        const int glide = (b->hz - a->hz) * step / span;
        const int fade = (b->level - a->level) * 65536 / span;
        const int hum_step = 87 * step / 2;
        int pitch = a->hz * step + glide * offset;
        int level = a->level * 65536 + fade * offset;
        const int pan = a->pan + (b->pan - a->pan) * offset / span;
        unsigned n = end - laser.position;
        if (n > count) {
            n = count;
        }
        count -= n;
        laser.position += n;
        while (n--) {
            /* Let the 87 Hz hum beat against the settling upper tone. */
            laser.hum += hum_step;
            laser.phase += pitch;
            const int upper = laser_wave(laser.phase);
            const int hum = laser_wave(laser.hum * 2 + (uint32_t)upper * 3600);
            const int buzz = laser_wave(laser.phase + (uint32_t)laser_wave(laser.phase * 2) * 9800);
            const int harmonics = laser_wave(laser.hum * 6) + laser_wave(laser.hum * 8) +
                                  (laser_wave(laser.phase * 4) >> 1);

            /* Excite the body near 660 Hz and the crackle near 4.6 kHz.
             * The 43.5 Hz ramp gives the contact a regular rasp. */
            laser.noise = laser.noise * 1664525u + 1013904223u;
            const int noise = (int16_t)(laser.noise >> 16);
            const int mid = resonate(&laser.body, noise, 433, 197);
            const int edge = resonate(&laser.edge, noise, -134, 242);
            const int ripple = 145 + (int)(laser.hum >> 24) + (upper >> 9);
            const int grit = ((mid + edge + (noise >> 2)) * ripple) >> 8;
            const int arc = (hum + (buzz >> 2) + (harmonics >> 3) + grit) * (level >> 16) >> 15;
            output[0] = clip_sample(output[0] + (arc * (128 - pan) >> 7));
            output[1] = clip_sample(output[1] + (arc * (128 + pan) >> 7));
            output += 2;
            pitch += glide;
            level += fade;
        }
        if (laser.position == end) {
            ++laser.next;
            if (laser.next == sizeof etch / sizeof *etch) {
                laser.next = 0;
            }
        }
    }
}

void ki_n64_ultra64_stop(void) {
    laser.next = 0;
    if (voice_address) {
        debugf("ULTRA64_VOICE stop samples=%u\n", voice_position);
    }
    voice_address = 0;
}

void ki_n64_ultra64_event(void *context, const KiSoundEvent *event) {
    if (event->direct && !event->value) {
        ki_n64_ultra64_stop();
    }
    if (event->direct && event->source == 0x88029f48 && event->value == 5432) {
        /* The beam also runs when the original arcade voice is used. */
        const int rate = audio_get_frequency();
        const bool supported_rate = rate >= 15600 && rate <= 15650;
        if (supported_rate) {
            laser = (Laser){.rate = rate, .next = 1, .noise = 1};
        }
        unsigned address = dfs_rom_addr("/ultra64-voice.ulaw");
        if (supported_rate && address && dfs_rom_size("/ultra64-voice.ulaw") == VOICE_SAMPLES) {
            voice_position = 0;
            voice_address = address;
            debugf("ULTRA64_VOICE start tick=%u samples=%u rate=%u\n", (unsigned)event->tick,
                   VOICE_SAMPLES, (unsigned)audio_get_frequency());
            return;
        }
    }
    ki_n64_audio_event(context, event);
}

static int decode_mulaw(unsigned code) {
    code ^= 255;
    int magnitude = (((code & 15) << 3) + 132) << ((code >> 4) & 7);
    return code & 128 ? 132 - magnitude : magnitude - 132;
}

typedef struct {
    unsigned address, size, next_block, sample_in_block;
    int predictor, step_index;
    _Alignas(16) uint8_t block[256];
} ComboVoice;

static ComboVoice ultra_combo, combo_breaker;
static const char ultra_combo_path[] = "/ultra-combo.adpcm";
static const char combo_breaker_path[] = "/combo-breaker.adpcm";

#ifdef KI_N64_ALT_MUSIC
static const char select_path[] = "/alt-select.adpcm";
static const char credits_path[] = "/alt-credits.adpcm";
#endif

unsigned ki_n64_audio_available_overrides(void) {
    unsigned flags = 0;
    if (dfs_rom_addr(ultra_combo_path) || dfs_rom_addr(combo_breaker_path)) {
        flags |= KI_AUDIO_ANNOUNCER;
    }
#ifdef KI_N64_ALT_MUSIC
    if (dfs_rom_addr(select_path)) {
        flags |= KI_AUDIO_SELECT_MUSIC;
    }
    if (dfs_rom_addr(credits_path)) {
        flags |= KI_AUDIO_CREDITS_MUSIC;
    }
#endif
    return flags;
}

/* Mono IMA WAV blocks start with one PCM sample and an index into the
 * standard step table, followed by two 4-bit deltas per byte. */
enum { IMA_BLOCK_SAMPLES = 1 + (sizeof ultra_combo.block - 4) * 2 };

static const int16_t ima_steps[] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};
static const int8_t ima_index_changes[] = {-1, -1, -1, -1, 2, 4, 6, 8};

enum { IMA_MAX_STEP = sizeof ima_steps / sizeof ima_steps[0] - 1 };

static bool combo_voice_start(ComboVoice *voice, const char *path) {
    unsigned address = dfs_rom_addr(path);
    if (!address) {
        return false;
    }
    int size = dfs_rom_size(path);
    assertf(size > 0 && size <= 32 * 1024 && size % sizeof voice->block == 0,
            "Invalid combo voice size");
    voice->address = address;
    voice->size = size;
    voice->next_block = voice->sample_in_block = 0;
    return true;
}

unsigned ki_n64_ultra_combo_ticks(void) {
    const int bytes = dfs_rom_addr(ultra_combo_path) ? dfs_rom_size(ultra_combo_path) : 0;
    const unsigned samples = bytes > 0 ? bytes / sizeof ultra_combo.block * IMA_BLOCK_SAMPLES : 0;
    return samples ? (samples * 59 + 15624) / 15625 : 196;
}

bool ki_n64_ultra_combo_start(unsigned tick) {
    if (!combo_voice_start(&ultra_combo, ultra_combo_path)) {
        return false;
    }
    debugf("ULTRA_COMBO_VOICE start tick=%u samples=%u\n", tick,
           ultra_combo.size / (unsigned)sizeof ultra_combo.block * IMA_BLOCK_SAMPLES);
    return true;
}

bool ki_n64_combo_breaker_start(unsigned tick) {
    if (!combo_voice_start(&combo_breaker, combo_breaker_path)) {
        return false;
    }
    debugf("COMBO_BREAKER_VOICE start tick=%u samples=%u\n", tick,
           combo_breaker.size / (unsigned)sizeof combo_breaker.block * IMA_BLOCK_SAMPLES);
    return true;
}

void ki_n64_combo_voices_stop(void) {
    ultra_combo.address = combo_breaker.address = 0;
}

static int combo_voice_sample(ComboVoice *voice) {
    const unsigned index = voice->sample_in_block;
    if (!index) {
        data_cache_hit_writeback_invalidate(voice->block, sizeof voice->block);
        dma_read(voice->block, voice->address + voice->next_block, sizeof voice->block);
        voice->next_block += sizeof voice->block;
        voice->predictor = (int16_t)(voice->block[0] | voice->block[1] << 8);
        voice->step_index = voice->block[2];
        assertf(voice->step_index <= IMA_MAX_STEP, "Invalid combo voice ADPCM step index");
    } else {
        const unsigned offset = index - 1;
        const unsigned code = (voice->block[4 + offset / 2] >> ((offset & 1) * 4)) & 15;
        const int magnitude = code & 7;
        const int difference = ((2 * magnitude + 1) * ima_steps[voice->step_index]) >> 3;
        voice->predictor = clip_sample(voice->predictor + (code & 8 ? -difference : difference));
        const int step = voice->step_index + ima_index_changes[magnitude];
        voice->step_index = step < 0 ? 0 : step > IMA_MAX_STEP ? IMA_MAX_STEP : step;
    }
    return voice->predictor;
}

#ifdef KI_N64_ALT_MUSIC
// One DMA block at a time. Both cues run at the 15625 Hz game DAC rate.
static ComboVoice music;
static unsigned music_samples, music_position;
static bool music_loops;

void ki_n64_music_stop(void) {
    if (music.address) {
        debugf("ALT_MUSIC stop samples=%u\n", music_position);
        music.address = 0;
    }
}

bool ki_n64_music_start(bool credits) {
    ki_n64_music_stop();
    const char *path = credits ? credits_path : select_path;
    unsigned address = dfs_rom_addr(path);
    if (!address) {
        return false;
    }
    int bytes = dfs_rom_size(path);
    _Alignas(16) uint32_t header[4];
    if (bytes <= (int)sizeof header) {
        return false;
    }
    data_cache_hit_writeback_invalidate(header, sizeof header);
    dma_read(header, address, sizeof header);
    const unsigned samples = header[0];
    if (!samples || samples > (credits ? 83u : 32u) * 15625 ||
        sizeof header +
                ((samples + IMA_BLOCK_SAMPLES - 1) / IMA_BLOCK_SAMPLES) * sizeof music.block !=
            (unsigned)bytes) {
        return false;
    }
    music.address = address + sizeof header;
    music.next_block = music.sample_in_block = music_position = 0;
    music_samples = samples;
    music_loops = !credits;
    debugf("ALT_MUSIC start credits=%u samples=%u\n", credits, samples);
    return true;
}

void ki_n64_music_mix(int16_t *output, unsigned count) {
    if (!music.address) {
        return;
    }
    for (unsigned i = 0; i < count; ++i) {
        output[i] = clip_sample(output[i] + combo_voice_sample(&music));
        if (++music.sample_in_block == IMA_BLOCK_SAMPLES) {
            music.sample_in_block = 0;
        }
        if (++music_position == music_samples) {
            if (!music_loops) {
                ki_n64_music_stop();
                return;
            }
            music.next_block = music.sample_in_block = music_position = 0;
            debugf("ALT_MUSIC loop samples=%u\n", music_samples);
        }
    }
}
#endif

static void combo_voice_mix(ComboVoice *voice, int16_t *output, unsigned count, const char *trace) {
    if (!voice->address) {
        return;
    }
    for (unsigned i = 0; i < count; ++i) {
        output[i] = clip_sample(output[i] + combo_voice_sample(voice));
        if (++voice->sample_in_block == IMA_BLOCK_SAMPLES) {
            voice->sample_in_block = 0;
            if (voice->next_block == voice->size) {
                voice->address = 0;
                debugf("%s complete samples=%u\n", trace,
                       voice->size / (unsigned)sizeof voice->block * IMA_BLOCK_SAMPLES);
                break;
            }
        }
    }
}

void ki_n64_combo_voices_mix(int16_t *output, unsigned count) {
    combo_voice_mix(&ultra_combo, output, count, "ULTRA_COMBO_VOICE");
    combo_voice_mix(&combo_breaker, output, count, "COMBO_BREAKER_VOICE");
}

int16_t *__real_audio_write_begin(void);
void __real_audio_write_end(void);
void __real_audio_close(void);

int16_t *__wrap_audio_write_begin(void) {
    output_buffer = __real_audio_write_begin();
    return output_buffer;
}

void __wrap_audio_write_end(void) {
    if (voice_address) {
        /* PI DMA requires an even cartridge address and an aligned destination.
         * The fixed DAC can submit any even buffer size and the asset is even. */
        static _Alignas(16) uint8_t samples[512];
        unsigned count = audio_get_buffer_length();
        unsigned remaining = VOICE_SAMPLES - voice_position;
        if (count > remaining) {
            count = remaining;
        }
        assertf(count <= sizeof samples && !(count & 1), "Unexpected Ultra64 DAC buffer");
        data_cache_hit_writeback_invalidate(samples, sizeof samples);
        dma_read(samples, voice_address + voice_position, count);
        for (unsigned i = 0; i < count; ++i) {
            int voice = decode_mulaw(samples[i]);
            for (unsigned channel = 0; channel < 2; ++channel) {
                unsigned at = 2 * i + channel;
                output_buffer[at] = clip_sample(output_buffer[at] + voice);
            }
        }
        voice_position += count;
        if (voice_position == VOICE_SAMPLES) {
            debugf("ULTRA64_VOICE complete samples=%u\n", voice_position);
            voice_address = 0;
        }
    }
    if (laser.next) {
        mix_laser(output_buffer, audio_get_buffer_length());
    }
    KI_AUDIO_TRACE(submit(output_buffer, audio_get_buffer_length()));
    __real_audio_write_end();
}

void __wrap_audio_close(void) {
    ki_n64_ultra64_stop();
    KI_AUDIO_TRACE(device_close());
    __real_audio_close();
}
