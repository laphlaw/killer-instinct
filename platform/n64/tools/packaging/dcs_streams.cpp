// Decode DCS streams from the arcade sound ROMs for the N64 asset bundle.
//
// Usage:
//   dcs_streams windows ROM_DIR OUTPUT_DIR KEY...
//     Write each stream's windows before the overlap step to OUTPUT_DIR/KEY.wav
//     (mono 16-bit, 31250 Hz). The file starts with one zero sample and ends
//     with 255 zero samples, so it holds (frames + 1) * 256 samples.
//   dcs_streams frames ROM_DIR OUTPUT KEY...
//     Write, for each stream, every frame's decoder state before and after the
//     frame and the nonzero coefficients the frame adds to the output buffer.
//
// KEY is the stream's chip select << 20 | ROM offset, in hexadecimal.
// build_playable_assets.py compiles this file with a copy of the decoder that
// calls the two ki_dcs_* hooks below.
#include "DCSDecoderNative.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

static std::array<int16_t, 256> window;
static std::vector<std::pair<unsigned, uint16_t>> coefficients;

// Called after the inverse transform, before the overlap is mixed in.
extern "C" void ki_dcs_window(const uint16_t *frame, const int *order) {
    for (int i = 0; i < 256; i += 2) {
        int p = order[i];
        window[i] = static_cast<int16_t>(frame[p]);
        window[i + 1] = static_cast<int16_t>(frame[p + 1]);
    }
}

// Called for each coefficient a 94x frame adds to the output buffer.
extern "C" void ki_dcs_coefficient(unsigned index, uint16_t scaled) {
    if (scaled) {
        coefficients.emplace_back(index, scaled);
    }
}

static void put16le(FILE *out, unsigned v) {
    fputc(v & 255, out);
    fputc((v >> 8) & 255, out);
}

static void put32le(FILE *out, unsigned v) {
    put16le(out, v);
    put16le(out, v >> 16);
}

static void put16be(FILE *out, unsigned v) {
    fputc((v >> 8) & 255, out);
    fputc(v & 255, out);
}

static void put32be(FILE *out, unsigned v) {
    put16be(out, v >> 16);
    put16be(out, v);
}

class Streams : public DCSDecoderNative {
  public:
    using DCSDecoderNative::DCSDecoderNative;

    bool is94() const {
        return osVersion == OSVersion::OS94;
    }

    // Start decoding the stream with this key at full gain.
    void open(unsigned key, Channel &channel) {
        for (auto address : ListStreams()) {
            auto p = MakeROMPointer(address);
            if ((static_cast<unsigned>(p.chipSelect) << 20 | ROMPointerOffset(p)) != key) {
                continue;
            }
            InitChannelStream(channel, p);
            InitStreamPlayback(channel);
            channel.mixingMultiplier = 32768;
            return;
        }
        throw std::runtime_error("no stream " + std::to_string(key));
    }

    void decode(Channel &channel) {
        memset(frameBuffer, 0, sizeof frameBuffer);
        decoderImpl->DecompressFrame(channel, frameBuffer);
        if (channel.stop) {
            throw std::runtime_error("corrupt stream");
        }
    }

    void windows(unsigned key, const std::string &directory) {
        Channel channel;
        open(key, channel);
        char name[32];
        snprintf(name, sizeof name, "/%06x.wav", key);
        FILE *out = fopen((directory + name).c_str(), "wb");
        if (!out) {
            throw std::runtime_error("cannot write " + directory + name);
        }
        unsigned frames = channel.audioStream.numFrames, samples = (frames + 1) * 256;
        fwrite("RIFF", 1, 4, out);
        put32le(out, 36 + samples * 2);
        fwrite("WAVEfmt ", 1, 8, out);
        put32le(out, 16);
        put16le(out, 1);
        put16le(out, 1);
        put32le(out, 31250);
        put32le(out, 62500);
        put16le(out, 2);
        put16le(out, 16);
        fwrite("data", 1, 4, out);
        put32le(out, samples * 2);
        // The N64 mixer reads its interpolation tap one sample ahead.
        put16le(out, 0);
        for (unsigned f = 0; f < frames; ++f) {
            decode(channel);
            decoderImpl->TransformFrame(0);
            for (auto s : window) {
                put16le(out, static_cast<uint16_t>(s));
            }
        }
        for (unsigned i = 0; i < 255; ++i) {
            put16le(out, 0);
        }
        if (fclose(out)) {
            throw std::runtime_error("cannot write " + directory + name);
        }
    }

    // One record per stream: key, frame count and header, then per frame the
    // 84-byte BoxingGymFrame record followed by its coefficients, big-endian.
    void frames(unsigned key, FILE *out) {
        Channel channel;
        open(key, channel);
        auto &stream = channel.audioStream;
        put32be(out, key);
        put16be(out, stream.numFrames);
        fwrite(stream.header, 1, sizeof stream.header, out);
        for (unsigned f = 0; f < stream.numFrames; ++f) {
            auto before = stream.playbackBitPtr;
            uint16_t bands[16];
            memcpy(bands, stream.bandTypeBuf, sizeof bands);
            coefficients.clear();
            decode(channel);
            const auto &after = stream.playbackBitPtr;
            put32be(out, ROMPointerOffset(before.p));
            put32be(out, before.buf);
            put32be(out, ROMPointerOffset(after.p));
            put32be(out, after.buf);
            for (auto band : bands) {
                put16be(out, band);
            }
            for (auto band : stream.bandTypeBuf) {
                put16be(out, band);
            }
            put16be(out, coefficients.size());
            fputc(before.nBits, out);
            fputc(after.nBits, out);
            for (auto &[index, scaled] : coefficients) {
                put32be(out, index << 16 | scaled);
            }
        }
    }
};

int main(int argc, char **argv) {
    try {
        if (argc < 5) {
            throw std::runtime_error("usage: dcs_streams windows|frames ROM_DIR OUTPUT KEY...");
        }
        const std::string mode = argv[1];
        DCSDecoder::MinHost host;
        Streams decoder(&host);
        static const int chips[] = {10, 11, 12, 13, 33, 34, 35, 36};
        std::vector<uint8_t> roms[8];
        for (int i = 0; i < 8; ++i) {
            std::string path = std::string(argv[2]) + "/u" + std::to_string(chips[i]) + "-l1";
            std::ifstream file(path, std::ios::binary);
            roms[i].assign(std::istreambuf_iterator<char>(file), {});
            if (roms[i].size() != 524288) {
                throw std::runtime_error("missing or short sound ROM " + path);
            }
            decoder.AddROM(i + 2, roms[i].data(), roms[i].size());
        }
        if (decoder.CheckROMs() != 1) {
            throw std::runtime_error("the sound ROMs failed the decoder's check");
        }
        decoder.HardBoot();
        decoder.SoftBoot();
        if (!decoder.IsRunning() || !decoder.is94()) {
            throw std::runtime_error("unexpected sound ROM version");
        }
        if (mode == "windows") {
            for (int i = 4; i < argc; ++i) {
                decoder.windows(strtoul(argv[i], nullptr, 16), argv[3]);
            }
        } else if (mode == "frames") {
            FILE *out = fopen(argv[3], "wb");
            if (!out) {
                throw std::runtime_error(std::string("cannot write ") + argv[3]);
            }
            for (int i = 4; i < argc; ++i) {
                decoder.frames(strtoul(argv[i], nullptr, 16), out);
            }
            if (fclose(out)) {
                throw std::runtime_error(std::string("cannot write ") + argv[3]);
            }
        } else {
            throw std::runtime_error("unknown mode " + mode);
        }
    } catch (std::exception &error) {
        fprintf(stderr, "dcs_streams: %s\n", error.what());
        return 1;
    }
}
