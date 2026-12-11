// Stands in for SDL2 where pcrecomp's dsound.c expects it: only the audio calls that file makes, on CoreAudio (port/coreaudio.c).
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef uint8_t Uint8; typedef uint32_t SDL_AudioDeviceID;
typedef struct { int freq; uint16_t format; uint8_t channels; uint16_t samples; void (*callback)(void *, Uint8 *, int); void *userdata; } SDL_AudioSpec;
#define AUDIO_S16SYS 0x8010
#define SDL_INIT_AUDIO 0x10u
#define SDL_HINT_NO_SIGNAL_HANDLERS ""
#define SDL_zero(x) memset(&(x), 0, sizeof(x))
#define SDL_SetHint(a, b) ((void)0)
#define SDL_InitSubSystem(f) 0
#define SDL_QuitSubSystem(f) ((void)0)
#define SDL_setenv(a, b, c) ((void)0)
#define SDL_GetCurrentAudioDriver() "CoreAudio"
#define SDL_GetError() "CoreAudio refused"
#define SDL_GetPerformanceCounter() clock_gettime_nsec_np(CLOCK_UPTIME_RAW)
#define SDL_GetPerformanceFrequency() 1000000000ull
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *name, int capture, const SDL_AudioSpec *want, SDL_AudioSpec *have, int changes);
void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int pause);
