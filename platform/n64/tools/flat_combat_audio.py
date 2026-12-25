"""Build the exact audio path used only during N64 flat combat."""

import hashlib
import re


def replace(source, old, new):
    assert source.count(old) == 1, (old, source.count(old))
    return source.replace(old, new)


def buffer_decoder(source):
    start = source.index("void DCSDecoderNative::DecoderImpl94x::DecompressFrame")
    end = source.index("void DCSDecoderNative::DecoderImpl93::DecompressFrame", start)
    section = replace(
        source[start:end],
        "    ROMBitPointer playbackBitPtr = stream.playbackBitPtr;",
        r"""    struct BlockReader : ROMBitPointer {
        explicit BlockReader(const ROMBitPointer &pointer)
            : ROMBitPointer(pointer), begin(p.offset), end(p.offset) {}
        unsigned begin, end;
        uint8_t block[32] = {};
        uint8_t nextByte() {
            if (!p.source) return *p++;
            if (p.offset >= end) {
                begin = p.offset;
                // Keep the original read failure if the stream exhausts the chip.
                if (begin >= p.source->size) return *p++;
                unsigned len = sizeof(block) - (begin % sizeof(block));
                const size_t remaining = p.source->size - begin;
                if (remaining < len) len = remaining;
                p.source->Read(begin, block, len);
                end = begin + len;
            }
            return block[p.offset++ - begin];
        }
        uint32_t Peek(int n) {
            while(nBits<=n) {
                buf|=static_cast<uint32_t>(nextByte())<<(24-nBits);
                nBits+=8;
            }
            return buf>>(32-n);
        }
        uint32_t Get(int n) {
            const uint32_t result=Peek(n);
            nBits-=n;
            buf<<=n;
            return result;
        }
        int32_t GetSigned(int n) {
            const uint32_t value=Get(n),sign=1u<<(n-1);
            return static_cast<int32_t>((value^sign)-sign);
        }
    };
    // A borrowed span is consumed before any other ROM cache lookup. The
    // persisted bit pointer still contains only the chip and logical offset.
    struct PageReader : ROMBitPointer {
        explicit PageReader(const ROMBitPointer &pointer) : ROMBitPointer(pointer) {}
        const uint8_t *start=nullptr, *cursor=nullptr, *end=nullptr;
        void commit() {
            if (cursor) p.offset+=static_cast<uint32_t>(cursor-start);
        }
        __attribute__((noinline)) uint8_t refill() {
            if (!p.source) return *p++;
            commit();
            unsigned length=0;
            start=ki_n64_audio_borrow_page(p.source->reader,p.source->readerContext,p.offset,&length);
            cursor=start;
            if (!start) {
                const size_t length = p.offset < p.source->size ?
                    std::min<size_t>(32 - p.offset%32, p.source->size - p.offset) : 1;
                throw ROMReadError{p.chipSelect, p.offset, length};
            }
            end=start+length;
            return *cursor++;
        }
        uint32_t Peek(int n) {
            while (nBits<=n) {
                const uint32_t value=cursor!=end ? *cursor++ : refill();
                buf|=value<<(24-nBits);
                nBits+=8;
            }
            return buf>>(32-n);
        }
        uint32_t Get(int n) {
            const uint32_t result=Peek(n);
            nBits-=n;
            buf<<=n;
            return result;
        }
        int32_t GetSigned(int n) {
            const uint32_t value=Get(n),sign=1u<<(n-1);
            return static_cast<int32_t>((value^sign)-sign);
        }
    };
    auto decode = [&](auto playbackBitPtr) {""",
    )
    section = replace(
        section,
        "    stream.playbackBitPtr = playbackBitPtr;",
        """    if constexpr (std::is_same_v<decltype(playbackBitPtr), PageReader>) playbackBitPtr.commit();
    stream.playbackBitPtr = playbackBitPtr;
    };
    if (ki_n64_audio_flat_active) {
        const auto *source=stream.playbackBitPtr.p.source;
        if (source && ki_n64_audio_can_borrow_page(source->reader))
            decode(PageReader(stream.playbackBitPtr));
        else decode(BlockReader(stream.playbackBitPtr));
    } else
        decode(ROMBitPointer(stream.playbackBitPtr));""",
    )
    declarations = (
        'extern "C" bool ki_n64_audio_can_borrow_page(DCSDecoder::ROMReadCallback);\n'
        'extern "C" const uint8_t *ki_n64_audio_borrow_page('
        "DCSDecoder::ROMReadCallback, void *, uint32_t, unsigned *);\n"
    )
    return source[:start] + declarations + section + source[end:]


def mixer(source):
    return (
        'extern "C" bool ki_n64_audio_flat_active;\n'
        + source
        + r"""
extern "C" bool ki_n64_audio_fused_logpcm(const uint16_t *frame,int shift,const int *order,
        uint16_t *output,uint16_t *overlap,const uint16_t *coeff) {
    if (!ki_n64_audio_flat_active || !(ki_logpcm_mode&1u) || ki_audio_dac_stride!=2) return false;
    unsigned rails=0,clamps=0;
    auto pair=[&](unsigned i,int32_t &a,int32_t &b) {
        const int32_t value=logpcm_sum[i/2];
        const int32_t mixed=value < -32768 ? -32768 : value > 32767 ? 32767 : value;
        clamps+=value!=mixed;
        rails+=2u*(mixed==32767||mixed==-32768);
        const int32_t source=(mixed*2)>>shift;
        const unsigned j=order[i];
        a=source+(static_cast<int16_t>(frame[j])>>shift);
        b=source+(static_cast<int16_t>(frame[j+1])>>shift);
        clamps+=a < -32768 || a > 32767;
        clamps+=b < -32768 || b > 32767;
        a=a < -32768 ? -32768 : a > 32767 ? 32767 : a;
        b=b < -32768 ? -32768 : b > 32767 ? 32767 : b;
    };
    for(unsigned i=0;i<16;i+=2) {
        int32_t a,b;pair(i,a,b);
        const int32_t first=a*coeff[i]+static_cast<int16_t>(overlap[i])*coeff[15-i];
        const int32_t second=b*coeff[i+1]+static_cast<int16_t>(overlap[i+1])*coeff[14-i];
        output[i]=static_cast<uint16_t>((first+16384)>>15);
        output[i+1]=static_cast<uint16_t>((second+16384)>>15);
    }
    for(unsigned i=16;i<240;i+=2) {
        int32_t a,b;pair(i,a,b);
        output[i]=a;
        output[i+1]=b;
    }
    for(unsigned i=240;i<256;i+=2) {
        int32_t a,b;pair(i,a,b);
        overlap[i-240]=a;
        overlap[i-239]=b;
    }
    if(logpcm_active>active_peak)active_peak=logpcm_active;
    selected_frames+=logpcm_active;++windows;++logpcm_windows;
    mixed_rails+=rails;output_clamps+=clamps;
    return true;
}
"""
    )


def fuse_rdft(source):
    source = replace(
        source,
        'extern "C" bool ki_n64_dcs_ifft(uint16_t *frame);',
        """extern "C" bool ki_n64_dcs_ifft(uint16_t *frame);
extern "C" void ki_n64_dcs_rdft_ifft(uint16_t *frame);""",
    )
    # Only the original 94x native fallback enters this transform. Leave
    # its classic CPU preprocessing and IFFT together outside flat fights.
    start = "    frameBuf[0x80] = MulSS(frameBuf[0x80], 0x8000);"
    end = "    // The half-rate LogPCM backend can consume the same FFT words"
    source = replace(
        source,
        start,
        """#if defined(KI_DCS_RSP_IFFT) && KI_DCS_RSP_IFFT
    if (ki_n64_audio_flat_active) {
        ki_n64_dcs_rdft_ifft(frameBuf);
    } else
#endif
    {
"""
        + start,
    )
    normalizer = "    p0 = frameBuf;\n    for (int i = 0 ; i < 0x0100 ; ++i, ++p0)"
    source = replace(source, normalizer, "    uint16_t *" + normalizer.lstrip())
    return replace(
        source,
        end,
        """    }
"""
        + end,
    )


def decoder(source):
    source = buffer_decoder(source)
    source = replace(
        source,
        'extern "C" bool ki_audio_mixer_direct_enabled;',
        """extern "C" bool ki_audio_mixer_direct_enabled;
extern "C" bool ki_n64_audio_flat_active;
extern "C" bool ki_n64_audio_fused_logpcm(const uint16_t *frame,int shift,const int *order,
        uint16_t *output,uint16_t *overlap,const uint16_t *coeff);""",
    )
    source = replace(
        source,
        "    // Apply volume normalization.  The intermediate calculations were",
        """    // The half-rate LogPCM backend can consume the same FFT words and
    // apply the original rounding, saturation, bit order and overlap in one pass.
#if defined(KI_DCS_VADPCM) && KI_DCS_VADPCM
    if (ki_n64_audio_fused_logpcm(frameBuf,volShift,bitRev9,decoder->outputBuffer,
                                decoder->overlapBuffer,overlapCoefficients))
        return;
#endif

    // Apply volume normalization.  The intermediate calculations were""",
    )

    return fuse_rdft(source)


def owner(source):
    source = replace(
        source,
        "static void rom_error(const DCSDecoder::ROMReadError &e) {",
        r"""extern "C" bool ki_n64_audio_can_borrow_page(DCSDecoder::ROMReadCallback reader) {
#if KI_N64_BOOT_DIAGNOSTICS
    if (checking_roms) return false;
#endif
    return reader==read_rom;
}
extern "C" const uint8_t *ki_n64_audio_borrow_page(DCSDecoder::ROMReadCallback reader,
        void *context,uint32_t offset,unsigned *length) {
    assertf(reader==read_rom, "Unsupported native audio page reader");
    const auto *chip=static_cast<const Rom*>(context);
    const auto *data=cache.borrow(chip->chip,offset);
    if (data) *length=KiAudioRomCache::PAGE-offset%KiAudioRomCache::PAGE;
    return data;
}

static void rom_error(const DCSDecoder::ROMReadError &e) {""",
    )
    wrapper = """
extern "C" { bool ki_n64_audio_flat_active=false; }

extern "C" void ki_n64_audio_tick_flat(void) {
    assertf(!ki_n64_audio_flat_active, "Nested flat audio tick");
    ki_n64_audio_flat_active=true;
    ki_n64_audio_tick();
    ki_n64_audio_flat_active=false;
}
"""
    return source + wrapper


def gate_main(source):
    source = replace(
        source,
        "static void finish_desert_rooftop_audio(void) {",
        """void ki_n64_audio_tick_flat(void);

static void finish_desert_rooftop_audio(void) {""",
    )
    return replace(
        source,
        "                    if(!ki_n64_frontend_audio_service(&frontend))ki_n64_audio_tick();",
        """                    if(!ki_n64_frontend_audio_service(&frontend)) {
                        if(frontend.active && frontend.session.phase==KI_SESSION_FIGHT && ki_arena_spec(arena))
                            ki_n64_audio_tick_flat();
                        else ki_n64_audio_tick();
                    }""",
    )


def gate_nonflat_main(source):
    source = replace(
        source,
        "static bool desert_rooftop_audio_pending;",
        """enum { ROOF_AUDIO_NONE, ROOF_AUDIO_STANDARD, ROOF_AUDIO_EXACT, ROOF_AUDIO_COLISEUM, ROOF_AUDIO_CANYON };
static unsigned desert_rooftop_audio_pending;
void ki_n64_audio_tick_coliseum(void);
void ki_n64_canyon_after_sky_submit(void (*work)(void));""",
    )
    source = replace(
        source,
        """    desert_rooftop_audio_pending = false;
    ki_desert_rooftop_rdp_after_submit(NULL);
    ki_n64_audio_tick();""",
        """    const unsigned route = desert_rooftop_audio_pending;
    desert_rooftop_audio_pending = ROOF_AUDIO_NONE;
    ki_desert_rooftop_rdp_after_submit(NULL);
    ki_n64_coliseum_after_rdp_submit(NULL);
    if (route == ROOF_AUDIO_COLISEUM) ki_n64_audio_tick_coliseum();
    else if (route == ROOF_AUDIO_CANYON) {
        ki_n64_canyon_after_sky_submit(NULL);
        ki_n64_boxing_gym_audio_leave();
        ki_n64_audio_tick_flat();
    }
    else if (route == ROOF_AUDIO_EXACT) ki_n64_audio_tick_flat();
    else ki_n64_audio_tick();""",
    )
    source = replace(
        source,
        """            else if (audio_enabled) {
                if (advance && stage_loaded""",
        """            else if (audio_enabled) {
                const bool exact_stage_audio = stage_loaded && !options_open && frontend.active &&
                    frontend.session.phase==KI_SESSION_FIGHT && !sim.stage_fall_scene.disabled &&
                    ((arena >= 5 && arena <= 9) || arena == 20);
                if (advance && stage_loaded""",
    )
    source = replace(
        source,
        "desert_rooftop_audio_pending = true;",
        """desert_rooftop_audio_pending = ROOF_AUDIO_STANDARD;
                    if (exact_stage_audio)
                        desert_rooftop_audio_pending = arena == 20 ? ROOF_AUDIO_COLISEUM :
                            arena == 5 ? ROOF_AUDIO_CANYON : ROOF_AUDIO_EXACT;""",
    )
    source = replace(
        source,
        "                     (arena == 6 && ki_castle_rooftop_rdp",
        """                     (exact_stage_audio && arena == 5 && ki_n64_canyon_horizon_rdp &&
                      ki_n64_canyon_quality == 4 && !ki_feedback_region_mode &&
                      ki_canyon_layer_enabled(ki_n64_canyon_layers, KI_CANYON_HORIZON) &&
                      !game.combat.finishing.tint && !game.combat.finishing.tint_target &&
                      !game.combat.finishing.flash_draw && !game.combat.announcer.danger_dialog) ||
                     (exact_stage_audio && arena == 20 && ki_n64_coliseum_rdp) ||
                     (arena == 6 && ki_castle_rooftop_rdp""",
    )
    source = replace(
        source,
        "            if (desert_rooftop_audio_pending) ki_desert_rooftop_rdp_after_submit(finish_desert_rooftop_audio);",
        """            if (desert_rooftop_audio_pending) {
                if (arena == 20) ki_n64_coliseum_after_rdp_submit(finish_desert_rooftop_audio);
                else if (arena == 5) ki_n64_canyon_after_sky_submit(finish_desert_rooftop_audio);
                else ki_desert_rooftop_rdp_after_submit(finish_desert_rooftop_audio);
            }""",
    )
    return replace(
        source,
        """                            ki_n64_boxing_gym_audio_leave();
                            ki_n64_audio_tick();""",
        """                            ki_n64_boxing_gym_audio_leave();
                            if (exact_stage_audio && arena == 20) ki_n64_audio_tick_coliseum();
                            else if (exact_stage_audio) ki_n64_audio_tick_flat();
                            else ki_n64_audio_tick();""",
    )


def coliseum_owner(source):
    source = replace(
        source,
        """extern "C" void ki_n64_audio_tick_flat(void) {
    assertf(!ki_n64_audio_flat_active, "Nested flat audio tick");
    ki_n64_audio_flat_active=true;
    ki_n64_audio_tick();
    ki_n64_audio_flat_active=false;
}""",
        """extern "C" { bool ki_n64_audio_transform_overlap = false; }

extern "C" void ki_n64_audio_tick_flat(void) {
    assertf(!ki_n64_audio_transform_overlap && !ki_n64_audio_flat_active,
            "Nested flat audio tick");
    ki_n64_audio_flat_active = true;
    ki_n64_audio_transform_overlap = ki_audio_dac_stride == 2 && (ki_logpcm_mode & 1u);
    ki_n64_audio_tick();
    ki_n64_audio_transform_overlap = false;
    ki_n64_audio_flat_active = false;
}""",
    )
    return (
        source
        + r"""
extern "C" void ki_n64_audio_tick_coliseum(void) {
    ki_n64_audio_tick_flat();
}
"""
    )


def coliseum_mixer(source):
    # Existing LogPCM page ownership stays per voice. Each call records the
    # original gain before the decoder advances its channel state.
    load = """    unsigned block=frame/8;
    if(v.block!=block){
        data_cache_hit_writeback_invalidate(v.data,sizeof v.data);
        dma_read(v.data,v.rom+block*1024,sizeof v.data);
        data_cache_hit_invalidate(v.data,sizeof v.data);
        v.block=block;++logpcm_reads;logpcm_bytes+=1024;
    }
    logpcm_accumulate(logpcm_sum,v.data+(frame%8)*128,gain);"""
    source = replace(
        source,
        load,
        """    if (ki_n64_audio_transform_overlap) {
        assertf(pending_logpcm_count < sizeof pending_logpcm / sizeof *pending_logpcm,
                "Too many deferred LogPCM voices in one block");
        pending_logpcm[pending_logpcm_count++] = {&v, frame, gain};
    } else {
        mix_logpcm_voice(v, frame, gain);
    }""",
    )
    source = replace(
        source,
        "static bool logpcm_voice(",
        """
extern "C" bool ki_n64_audio_transform_overlap;
struct PendingLogPCMVoice {
    LogPCMVoice *voice;
    unsigned frame, gain;
};
static PendingLogPCMVoice pending_logpcm[sizeof logpcm_voices / sizeof *logpcm_voices];
static unsigned pending_logpcm_count;

static inline void mix_logpcm_voice(LogPCMVoice &v, unsigned frame, unsigned gain) {
"""
        + load
        + """
}

extern "C" void ki_n64_audio_mix_pending_logpcm(void) {
    for (unsigned i = 0; i < pending_logpcm_count; ++i) {
        const auto &entry = pending_logpcm[i];
        mix_logpcm_voice(*entry.voice, entry.frame, entry.gain);
    }
    pending_logpcm_count = 0;
}

static bool logpcm_voice(""",
    )
    source = replace(
        source,
        "static void logpcm_prepare(){",
        """static void logpcm_prepare(){
    if (pending_logpcm_count) ki_n64_audio_mix_pending_logpcm();""",
    )
    source = replace(
        source,
        "    assertf(initialized&&!control_pending,",
        "    assertf(initialized&&!control_pending&&!pending_logpcm_count,",
    )
    source = replace(
        source,
        '    assertf(!control_pending,"Closing mixer with pending control overlap");',
        '    assertf(!control_pending&&!pending_logpcm_count,"Closing mixer with pending control overlap");',
    )
    return replace(
        source,
        "    unsigned rails=0,clamps=0;\n    auto pair=",
        """    if (pending_logpcm_count) ki_n64_audio_mix_pending_logpcm();
    unsigned rails=0,clamps=0;
    auto pair=""",
    )


def coliseum_decoder(source):
    source = replace(
        source,
        'extern "C" void ki_n64_dcs_rdft_ifft(uint16_t *frame);',
        """
extern "C" void ki_n64_dcs_rdft_ifft(uint16_t *frame);
extern "C" void ki_n64_dcs_rdft_ifft_in_place(uint16_t *frame, void (*work)(void *), void *context);
extern "C" bool ki_n64_audio_transform_overlap;
extern "C" void ki_n64_audio_mix_pending_logpcm(void);
static DCSDecoderNative *prepared_gain_owner;

template<class Channels, class Version>
static inline void prepare_mixing_gains(Channels &channel, Version osVersion);
""".strip(),
    )
    source = replace(
        source,
        "        ki_n64_dcs_rdft_ifft(frameBuf);",
        """        if (ki_n64_audio_transform_overlap) {
            static_assert(sizeof decoder->frameBuffer >= 528, "Native RDFT cache line extent");
            ki_n64_dcs_rdft_ifft_in_place(frameBuf, [](void *context) {
                auto *owner = static_cast<DCSDecoderNative *>(context);
                assert(prepared_gain_owner == nullptr);
                ki_n64_audio_mix_pending_logpcm();
                // Current-block gains were captured when the streams advanced.
                prepare_mixing_gains(owner->channel, owner->osVersion);
                prepared_gain_owner = owner;
            }, decoder);
        } else {
            ki_n64_dcs_rdft_ifft(frameBuf);
        }""",
    )
    source = replace(
        source,
        "void DCSDecoderNative::UpdateMixingLevels()\n{",
        """
template<class Channels, class Version>
static inline void prepare_mixing_gains(Channels &channel, Version osVersion)
{
    constexpr int MAX_CHANNELS = sizeof channel / sizeof channel[0];""".lstrip(),
    )
    a = source.index(
        "static inline void prepare_mixing_gains(Channels &channel, Version osVersion)\n{"
    )
    b = source.index("    // process channel timers", a)
    gains = replace(source[a:b], "osVersion == OSVersion::OS93a", "osVersion == Version::OS93a")
    return (
        "#include <cassert>\n"
        + source[:a]
        + gains
        + """}

void DCSDecoderNative::UpdateMixingLevels()
{
#if defined(KI_DCS_RSP_IFFT) && KI_DCS_RSP_IFFT
    assert(prepared_gain_owner == nullptr || prepared_gain_owner == this);
    if (prepared_gain_owner) {
        prepared_gain_owner = nullptr;
    } else
#endif
    {
        prepare_mixing_gains(channel, osVersion);
    }
    // Host event timers retain their position after completed output.
"""
        + source[b:]
    )


PINS = {
    "build/n64-audio-control-overlap-401-on/DCSDecoderNative.cpp": "fed52f51b7fb432349398e03f3c57ebfc4ed5d2ebe392859282fc0c1ca394dfa",
    "build/n64-audio-control-overlap-401-on/DCSDecoderNative.h": "06d4a99bfc7b6d502afe9b445e24f13c7136f517f75169b1e5d4e6f214f9fdd7",
    "build/n64-audio-control-overlap-401-on/DCSDecoder.h": "dcc7ff069e1ba124b628ea74dd2eb4d95cf82803c8e6b31769695d6448a5117c",
    "build/n64-audio-control-overlap-401-on/PlatformSpecific.h": "982aa684a67d31beeec0b58a8cc60e2e3a75723b530a798b0d20611a44dc20ae",
    "build/n64-audio-control-overlap-401-on/Makefile": "85214811e5a17a5c7b3932424edae11290f4195fc60e89e43975150abbaf82de",
    "build/n64-audio-control-overlap-401-on/DCSDecoderNative.o": "6869945b1cbe81e42554d9f6bf866f7b76e50820c0809402dcfd87e20c2af2d5",
    "build/n64-playable-logpcm-407/audio/audio.cpp": "cee2054f42afa5990b02d0809c6dbb7c0489929951f4976d000ca75c8f9e0d8c",
    "build/n64-playable-logpcm-407/audio/Makefile": "970c29ee96a40f5199eacda19e22c18dc906014c24fc56a035962c4f053bc3b2",
    "build/n64-playable-logpcm-407/audio/audio.o": "dd0db8e18e1ab9d7e155e40443cffb99f47395474ab55be006f0672f37cd992c",
    "build/n64-playable-logpcm-407/audio/audio_rom_cache_policy.h": "44449dba50250e7c109b96a4bf9a623e188aab39d930c40e7406569961ec7039",
    "build/n64-playable-logpcm-407/audio/DCSDecoderNative.h": "06d4a99bfc7b6d502afe9b445e24f13c7136f517f75169b1e5d4e6f214f9fdd7",
    "build/n64-playable-logpcm-407/audio/DCSDecoder.h": "dcc7ff069e1ba124b628ea74dd2eb4d95cf82803c8e6b31769695d6448a5117c",
    "build/n64-playable-logpcm-407/audio/PlatformSpecific.h": "982aa684a67d31beeec0b58a8cc60e2e3a75723b530a798b0d20611a44dc20ae",
}
MIXER_SHA = "a2e54d9d8194da2cc2b4db475c2096e545931da37a0bac1dd25d560310cd9bb8"


def _require_digest(path, expected):
    blob = path.read_bytes()
    if hashlib.sha256(blob).hexdigest() != expected:
        raise ValueError(f"Unexpected retained flat audio input: {path}")
    return blob


SPECTRAL_DECK_SHA = "57b6899f906781aa9d2dd0c0ead9dd2c050573de8c79f59deb84701a62fd5fc0"
SPECTRAL_CHIP_PINS = {
    "u11-l1": "392bbbc0117ae29af1a8d3757d39565ba62ad980716c74d5469d22682512ac12",
    "u33-l1": "5ad45489cb0596a25f8c30a40a5bfbee3b57e828f12ef81e62456e2eb849d0ee",
}


def spectral_decoder(source):
    start = source.index("void DCSDecoderNative::DecoderImpl94x::DecompressFrame(")
    end = source.index("void DCSDecoderNative::DecoderImpl93::DecompressFrame(", start)
    anchor = "    const uint8_t *hdr = &stream.header[0];"
    section = replace(
        source[start:end],
        anchor,
        anchor
        + r"""
    const SpectralFrame *cached=nullptr;
    const uint32_t *deltas=nullptr;
    if(ki_n64_audio_flat_active && ki_n64_audio_spectral_rom_lineage && !channel.stop) {
        const auto ptr=stream.headerPtr-2;
        const unsigned key=(ptr.chipSelect<<20)|decoder->ROMPointerOffset(ptr);
        const SpectralFrame *entries=nullptr;
        const uint16_t *cuts=nullptr;
        const uint8_t *source_header=nullptr;
        unsigned nframes=0, stream_frames=0;
        if(key==0x118e7e) {
            entries=clip_entries_118e7e;cuts=clip_cuts_118e7e;deltas=clip_deltas_118e7e;
            source_header=clip_header_118e7e;nframes=sizeof clip_cuts_118e7e/sizeof *cuts-1;
            stream_frames=clip_stream_frames_118e7e;
        } else if(key==0x418a6c) {
            entries=clip_entries_418a6c;cuts=clip_cuts_418a6c;deltas=clip_deltas_418a6c;
            source_header=clip_header_418a6c;nframes=sizeof clip_cuts_418a6c/sizeof *cuts-1;
            stream_frames=clip_stream_frames_418a6c;
        }
        unsigned f=stream.numFrames-stream.frameCounter;
        const auto &at=stream.playbackBitPtr;
        if(entries && stream_frames==(unsigned)stream.numFrames && f<nframes && at.p.chipSelect==ptr.chipSelect && at.p.source==ptr.source) {
            for(unsigned i=cuts[f];i<cuts[f+1];++i) {
                const auto &one=entries[i];
                if(one.gain==channel.mixingMultiplier && one.before_offset==at.p.offset && one.before_buf==at.buf &&
                   one.before_nbits==at.nBits && !memcmp(one.before_bands,stream.bandTypeBuf,sizeof one.before_bands) &&
                   !memcmp(source_header,hdr,sizeof stream.header)) {
                    cached=&one;
                    break;
                }
            }
        }
    }
    if(cached) {
        uint16_t *dst=outputBuffer;
        const uint16_t before=dst[1];
        const uint32_t *first=deltas+cached->first_delta;
        const uint32_t *end=first+cached->delta_count;
        for(;first!=end;++first) {
            const uint32_t packed=*first;
            dst[packed>>16]+=static_cast<uint16_t>(packed);
        }
        const auto delta=SaturateInt16(static_cast<int32_t>(SIGNED(dst[1]))-static_cast<int32_t>(SIGNED(before)));
        dst[0]=SaturateInt16(static_cast<int32_t>(SIGNED(delta))+static_cast<int32_t>(SIGNED(dst[0])));
        dst[1]=before;
        memcpy(stream.bandTypeBuf,cached->after_bands,sizeof cached->after_bands);
        auto &at=stream.playbackBitPtr;
        at.p.offset=cached->after_offset;
        at.buf=cached->after_buf;
        at.nBits=cached->after_nbits;
        ki_n64_audio_spectral_admitted();
        return;
    }

""",
    )
    return (
        '#include "spectral-deck.h"\n'
        'extern "C" bool ki_n64_audio_spectral_rom_lineage;\n'
        'extern "C" void ki_n64_audio_spectral_admitted(void);\n'
        + source[:start]
        + section
        + source[end:]
    )


def spectral_owner(source):
    source = 'extern "C" { bool ki_n64_audio_spectral_rom_lineage=false; }\n' + source
    source = replace(
        source,
        "    if(single_stream)sd_stream.reset",
        '    ki_n64_audio_spectral_rom_lineage=!single_stream && !strcmp(ki_n64_assets_source(),"rom");\n'
        "    if(single_stream)sd_stream.reset",
    )
    return (
        source
        + r"""
extern "C" void ki_n64_audio_spectral_admitted(void) {
    static bool noted;
    if (!noted) {
        noted=true;
        debugf("AUDIO_SPECTRAL_ACTIVE prefix_frames=32 exact_gain=1 exact_cursor=1 exact_bands=1\n");
    }
}
"""
    )


def selected_stream_counts(source):
    return replace(
        source,
        r"""extern "C" bool ki_n64_dcs_vadpcm_voice(unsigned ch,unsigned key,unsigned frame,unsigned gain){
    assertf(ch<8&&gain<=65535,"Invalid VADPCM voice");
    if(policy_catalogue==74&&(key==0x31f52a||key==0x607e14||key==0x60000e||key==0x62b560)){cpu_required=true;++fallback_frames;return false;}
    if(policy_catalogue!=80&&(key==0x77834e||key==0x40ac1c)){cpu_required=true;++fallback_frames;return false;}
    unsigned lo=0,hi=sizeof ki_vadpcm_bank/sizeof *ki_vadpcm_bank;
    while(lo<hi){unsigned mid=(lo+hi)/2;if(ki_vadpcm_bank[mid].key<key)lo=mid+1;else hi=mid;}
    if(lo==sizeof ki_vadpcm_bank/sizeof *ki_vadpcm_bank||ki_vadpcm_bank[lo].key!=key){cpu_required=true;++fallback_frames;return false;}
""",
        r"""static int ki_audio_catalogue_index(unsigned key) {
    if(policy_catalogue==74&&(key==0x31f52a||key==0x607e14||key==0x60000e||key==0x62b560))return -1;
    if(policy_catalogue!=80&&(key==0x77834e||key==0x40ac1c))return -1;
    unsigned lo=0,hi=sizeof ki_vadpcm_bank/sizeof *ki_vadpcm_bank;
    while(lo<hi){unsigned mid=(lo+hi)/2;if(ki_vadpcm_bank[mid].key<key)lo=mid+1;else hi=mid;}
    if(lo==sizeof ki_vadpcm_bank/sizeof *ki_vadpcm_bank||ki_vadpcm_bank[lo].key!=key)return -1;
    return lo;
}
extern "C" bool ki_n64_dcs_logpcm_frame_count(unsigned key,uint16_t *frames) {
    if(!initialized || !(ki_logpcm_mode&1u)) return false;
    int index=ki_audio_catalogue_index(key);
    if(index<0)return false;
    *frames=ki_vadpcm_bank[index].frames;
    return true;
}
extern "C" bool ki_n64_dcs_vadpcm_voice(unsigned ch,unsigned key,unsigned frame,unsigned gain){
    assertf(ch<8&&gain<=65535,"Invalid VADPCM voice");
    int lo=ki_audio_catalogue_index(key);
    if(lo<0){cpu_required=true;++fallback_frames;return false;}
""",
    )


def reuse_stream_counts(source):
    source = replace(
        source,
        'extern "C" void ki_n64_audio_spectral_admitted(void);',
        'extern "C" void ki_n64_audio_spectral_admitted(void);\n'
        'extern "C" bool ki_n64_dcs_logpcm_frame_count(unsigned,uint16_t*);',
    )
    return replace(
        source,
        "    auto nFrames = streamPtr.GetU16();",
        r"""    uint16_t nFrames;
    if (ki_n64_audio_flat_active && ki_n64_audio_spectral_rom_lineage && streamPtr.source &&
        ki_n64_dcs_logpcm_frame_count((streamPtr.chipSelect<<20)|streamPtr.offset,&nFrames)) {
        streamPtr.Modify(2);
    } else {
        nFrames=streamPtr.GetU16();
    }""",
    )


# Ordered by the original DCS chip selector.
LOGPCM_FRAME_COUNT_ROMS = (
    ("u10-l1", "7eabb226c07af248b558246195102cdd620716ec9363ded685233fde72788b72"),
    ("u11-l1", "392bbbc0117ae29af1a8d3757d39565ba62ad980716c74d5469d22682512ac12"),
    ("u12-l1", "e6f3ba59249a3552fe501892c34d01e0ef10fe4bce16e9ad8e4b93cd3d66a213"),
    ("u13-l1", "9ed57e62c8c45f691d02b329c8acd1f8aedf885bcf5d1b0a020d08390261e7ac"),
    ("u33-l1", "5ad45489cb0596a25f8c30a40a5bfbee3b57e828f12ef81e62456e2eb849d0ee"),
    ("u34-l1", "fe78e1226e2c30ae269a3ae779106dbafb076e797b17857c50cd5043777f1fff"),
    ("u35-l1", "317dba6f4f25bfb45a6b8980fde27186b26deecec762046ba0f87c65308536b5"),
    ("u36-l1", "1986c556a30c4d1d6284434312cd1899c5902ed3b014592444f6c1fb4a4f197e"),
)


def verify_logpcm_frame_counts(audio, catalogue):
    # The runtime uses catalogue counts in place of the original two-byte read.
    # Verify every row against the exact cartridge chips used by this build.
    chips = [_require_digest(audio / name, digest) for name, digest in LOGPCM_FRAME_COUNT_ROMS]
    rows = [
        (int(key, 16), int(frames))
        for key, frames in re.findall(r"\{0x([0-9a-f]+),(\d+)\}", catalogue.read_text())
    ]
    if not rows or [key for key, _ in rows] != sorted({key for key, _ in rows}):
        raise ValueError("Unsorted or empty LogPCM catalogue")
    for key, frames in rows:
        chip, offset = key >> 20, key & 0xFFFFF
        if chip >= len(chips) or offset + 2 > len(chips[chip]):
            raise ValueError(f"Invalid LogPCM source location {key:06x}")
        if int.from_bytes(chips[chip][offset : offset + 2], "big") != frames or not frames:
            raise ValueError(f"LogPCM source frame count differs at {key:06x}")


def prepare(root, out, music, objects, spectral_clash=False):
    for path, expected in PINS.items():
        _require_digest(root / path, expected)
    native = root / "build/n64-audio-control-overlap-401-on"
    runtime = root / "build/n64-playable-logpcm-407/audio"
    _require_digest(
        objects["DCSDecoderNative.o"],
        PINS["build/n64-audio-control-overlap-401-on/DCSDecoderNative.o"],
    )
    _require_digest(objects["audio.o"], PINS["build/n64-playable-logpcm-407/audio/audio.o"])
    mixer_path = music / "audio_vadpcm.cpp"
    mix = _require_digest(mixer_path, MIXER_SHA).decode()
    native_source = out / "DCSDecoderNative.cpp"
    audio_source = out / "audio.cpp"
    cache_name = "audio_rom_cache_policy.h"
    cache = _require_digest(
        runtime / cache_name, PINS[f"build/n64-playable-logpcm-407/audio/{cache_name}"]
    ).decode()
    cache = replace(
        cache,
        "    unsigned active_slots=SLOTS;",
        "    unsigned active_slots=SLOTS;\n    uint8_t last_used[SLOTS / 2] = {};",
    )
    # Reuse the existing page owner and miss policy for copied and borrowed reads.
    cache = replace(
        cache,
        r"""    bool read(unsigned chip,uint32_t offset,uint8_t *out,size_t length) {
        if(!source||chip>=8||offset>ROM_BYTES||length>ROM_BYTES-offset||(!out&&length)){++errors;return false;}
        while(length) {
            unsigned page=offset/PAGE,index=(ki_audio_exact_flags&1)?((page+chip*31)&(active_slots-1)):((page+chip*31)%active_slots);
            uint32_t tag=chip*(ROM_BYTES/PAGE)+page;
            auto &p=pages[index];
            if(p.tag!=tag) {
                if(!source(context,chip,page*PAGE,p.bytes,PAGE)){p.tag=UINT32_MAX;++errors;return false;}
                p.tag=tag;++misses;bytes+=PAGE;
            } else ++hits;
            size_t n=PAGE-offset%PAGE;if(n>length)n=length;
            std::memcpy(out,p.bytes+offset%PAGE,n);out+=n;offset+=n;length-=n;
        }
        return true;
    }""",
        r"""    // A page view is consumed synchronously, before another cache lookup.
    const uint8_t *borrow(unsigned chip,uint32_t offset) {
        if (!source || chip>=8 || offset>=ROM_BYTES) { ++errors; return nullptr; }
        const unsigned page=offset/PAGE;
        const unsigned hash=page+chip*33;
        const unsigned index=(ki_audio_exact_flags&1)?(hash&(active_slots-1)):(hash%active_slots);
        const uint32_t tag=chip*(ROM_BYTES/PAGE)+page;
        // Keep two colliding streams resident without adding ROM page storage.
        unsigned slot=index;
        if (active_slots==SLOTS) {
            const unsigned first=index & ~1u;
            if (pages[first].tag==tag)
                slot=first;
            else if (pages[first+1].tag==tag)
                slot=first+1;
            else if (pages[first].tag==UINT32_MAX)
                slot=first;
            else if (pages[first+1].tag==UINT32_MAX)
                slot=first+1;
            else
                slot=first + (last_used[first/2]^1u);
        }
        auto &p=pages[slot];
        if (p.tag!=tag) {
            if (!source(context,chip,page*PAGE,p.bytes,PAGE)) {
                p.tag=UINT32_MAX;
                ++errors;
                return nullptr;
            }
            p.tag=tag;
            ++misses;
            bytes+=PAGE;
        } else ++hits;
        if (active_slots==SLOTS) last_used[slot/2]=slot&1;
        return p.bytes+offset%PAGE;
    }
    bool read(unsigned chip,uint32_t offset,uint8_t *out,size_t length) {
        if(!source||chip>=8||offset>ROM_BYTES||length>ROM_BYTES-offset||(!out&&length)){++errors;return false;}
        while (length) {
            const auto *data=borrow(chip,offset);
            if (!data) return false;
            size_t count=PAGE-offset%PAGE;
            if (count>length) count=length;
            std::memcpy(out,data,count);
            out+=count;
            offset+=count;
            length-=count;
        }
        return true;
    }""",
    )
    (out / cache_name).write_text(cache)
    native_text = decoder((native / "DCSDecoderNative.cpp").read_text())
    audio_text = owner((runtime / "audio.cpp").read_text())
    if spectral_clash:
        native_header = (native / "DCSDecoderNative.h").read_text()
        (out / "DCSDecoderNative.h").write_text(
            replace(
                native_header,
                "    uint16_t frameBuffer[0x200];",
                "    alignas(16) uint16_t frameBuffer[0x200];",
            )
        )
        for chip, pin in SPECTRAL_CHIP_PINS.items():
            _require_digest(out / "sky-romfs" / "audio" / chip, pin)
        (out / "spectral-deck.h").write_bytes(
            _require_digest(
                root / "platform/n64/src/audio/audio_spectral_clash_deck.h", SPECTRAL_DECK_SHA
            )
        )
        verify_logpcm_frame_counts(out / "sky-romfs" / "audio", music / "audio-vadpcm-bank.h")
        native_text = coliseum_decoder(reuse_stream_counts(spectral_decoder(native_text)))
        mix = coliseum_mixer(mixer(selected_stream_counts(mix)))
        audio_text = coliseum_owner(spectral_owner(audio_text))
    else:
        mix = mixer(mix)
    native_source.write_text(native_text)
    audio_source.write_text(audio_text)
    mixer_path.write_text(mix)
    main_path = out / "main.c"
    main_path.write_text(gate_main(main_path.read_text()))
    return {"DCSDecoderNative.o": (native_source, native), "audio.o": (audio_source, runtime)}
