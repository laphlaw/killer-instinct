// Render one DCS sound command from the arcade sound ROMs to 31250 Hz PCM.
//
// Usage: render_dcs_cue ROM_DIR COMMAND VOLUME SAMPLES OUTPUT
// ROM_DIR holds u10-l1 .. u36-l1. The output is mono 16-bit little-endian PCM,
// starting at the sample where the command is written to the decoder.
#include "DCSDecoderNative.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

int main(int argc, char **argv) {
    if (argc != 6) {
        fprintf(stderr, "usage: %s ROM_DIR COMMAND VOLUME SAMPLES OUTPUT\n", argv[0]);
        return 2;
    }
    const int command = atoi(argv[2]), volume = atoi(argv[3]);
    const long samples = atol(argv[4]);
    DCSDecoder::MinHost host;
    DCSDecoderNative decoder(&host);
    static const int chips[] = {10, 11, 12, 13, 33, 34, 35, 36};
    std::vector<unsigned char> roms[8];
    for (int i = 0; i < 8; i++) {
        std::string path = std::string(argv[1]) + "/u" + std::to_string(chips[i]) + "-l1";
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            fprintf(stderr, "missing sound ROM %s\n", path.c_str());
            return 3;
        }
        roms[i].assign(std::istreambuf_iterator<char>(file), {});
        decoder.AddROM(i + 2, roms[i].data(), roms[i].size());
    }
    if (decoder.CheckROMs() != 1) {
        fprintf(stderr, "the sound ROMs failed the decoder's check\n");
        return 3;
    }
    decoder.SetDefaultVolume(volume);
    decoder.HardBoot();
    decoder.SoftBoot();
    if (!decoder.IsRunning()) {
        fprintf(stderr, "%s\n", decoder.GetErrorMessage().c_str());
        return 4;
    }
    decoder.WriteDataPort(command >> 8);
    decoder.WriteDataPort(command & 255);
    FILE *out = fopen(argv[5], "wb");
    if (!out) {
        return 5;
    }
    for (long i = 0; i < samples; i++) {
        int16_t sample = decoder.GetNextSample();
        unsigned char bytes[2] = {static_cast<unsigned char>(sample & 255),
                                  static_cast<unsigned char>((sample >> 8) & 255)};
        fwrite(bytes, 1, 2, out);
    }
    fclose(out);
    if (!decoder.IsRunning()) {
        fprintf(stderr, "%s\n", decoder.GetErrorMessage().c_str());
        return 6;
    }
    return 0;
}
