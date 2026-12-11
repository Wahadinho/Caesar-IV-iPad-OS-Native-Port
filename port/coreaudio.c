// The speakers, for the runtime's DirectSound mixer. MUTE=1 (and any scripted test) runs the mixer in real time without sound.
#include <AudioToolbox/AudioToolbox.h>
#include <SDL2/SDL.h>
#include <stdio.h>
static FILE *rec;        // RECORD=file: raw 16-bit stereo 44.1 kHz, as sent to the speakers
static AudioQueueRef q; static SDL_AudioSpec spec;
static void more(void *u, AudioQueueRef a, AudioQueueBufferRef b) { (void)u; spec.callback(spec.userdata, b->mAudioData, (int)b->mAudioDataBytesCapacity); b->mAudioDataByteSize = b->mAudioDataBytesCapacity; if (rec) fwrite(b->mAudioData, 1, b->mAudioDataByteSize, rec); AudioQueueEnqueueBuffer(a, b, 0, NULL); }
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *name, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *have, int changes) {
    (void)name, (void)capture, (void)changes; if (q) return 1; spec = *want; if (have) *have = *want;
    AudioStreamBasicDescription f = { .mSampleRate = want->freq, .mFormatID = kAudioFormatLinearPCM, .mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked, .mBytesPerPacket = 2u * want->channels, .mFramesPerPacket = 1, .mBytesPerFrame = 2u * want->channels, .mChannelsPerFrame = want->channels, .mBitsPerChannel = 16 };
    if (AudioQueueNewOutput(&f, more, NULL, NULL, NULL, 0, &q)) { q = NULL; return 0; }
    if (getenv("RECORD")) rec = fopen(getenv("RECORD"), "wb");
    if (getenv("MUTE") || getenv("SHOT") || getenv("INPUT")) AudioQueueSetParameter(q, kAudioQueueParam_Volume, 0);
    return 1;
}
void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int pause) {
    (void)d; if (pause) { AudioQueuePause(q); return; }
    for (int i = 0; i < 3; i++) { AudioQueueBufferRef b; if (!AudioQueueAllocateBuffer(q, spec.samples * 2u * spec.channels, &b)) more(NULL, q, b); }
    AudioQueueStart(q, NULL);
}
