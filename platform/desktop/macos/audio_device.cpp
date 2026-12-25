#include "platform/desktop/game/audio_device.h"
#include <AudioToolbox/AudioToolbox.h>
#include <cstdio>
static AudioQueueRef queue;
static AudioQueueBufferRef buffers[3];
static KiAudioPull pull;
static unsigned buffer_samples;

static void callback(void *, AudioQueueRef q, AudioQueueBufferRef buffer) {
    pull(static_cast<int16_t *>(buffer->mAudioData), buffer_samples);
    buffer->mAudioDataByteSize = buffer_samples * sizeof(int16_t);
    AudioQueueEnqueueBuffer(q, buffer, 0, nullptr);
}

bool ki_audio_device_open(KiAudioPull callback_pull, unsigned samples) {
    pull = callback_pull;
    buffer_samples = samples;
    AudioStreamBasicDescription format = {};
    format.mSampleRate = 31250;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
    format.mBytesPerPacket = format.mBytesPerFrame = 2;
    format.mFramesPerPacket = 1;
    format.mChannelsPerFrame = 1;
    format.mBitsPerChannel = 16;
    OSStatus err = AudioQueueNewOutput(&format, callback, nullptr, nullptr, nullptr, 0, &queue);
    if (err) {
        fprintf(stderr, "AudioQueueNewOutput failed: %d\n", (int)err);
        return false;
    }
    for (auto &b : buffers) {
        if ((err = AudioQueueAllocateBuffer(queue, buffer_samples * 2, &b))) {
            fprintf(stderr, "Audio buffer failed: %d\n", (int)err);
            ki_audio_device_close();
            return false;
        }
    }
    return true;
}

bool ki_audio_device_start() {
    for (auto b : buffers) {
        callback(nullptr, queue, b);
    }
    OSStatus err = AudioQueueStart(queue, nullptr);
    if (err) {
        fprintf(stderr, "AudioQueueStart failed: %d\n", (int)err);
    }
    return !err;
}

void ki_audio_device_reset() {
    AudioQueueStop(queue, true);
    AudioQueueReset(queue);
}

void ki_audio_device_pause(bool value) {
    if (value) {
        AudioQueuePause(queue);
    } else {
        AudioQueueStart(queue, nullptr);
    }
}

void ki_audio_device_close() {
    if (queue) {
        AudioQueueStop(queue, true);
        AudioQueueDispose(queue, true);
        queue = nullptr;
    }
}
