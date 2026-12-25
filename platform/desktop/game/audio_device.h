#pragma once
#include <cstdint>
/* The engine owns PCM/ring timing. Backends only pull fixed-size blocks and
 * present them to the device; they never run gameplay or decode content. */
using KiAudioPull = void (*)(int16_t *, unsigned);
bool ki_audio_device_open(KiAudioPull pull, unsigned samples_per_buffer);
bool ki_audio_device_start();
void ki_audio_device_reset();
void ki_audio_device_pause(bool paused);
void ki_audio_device_close();
