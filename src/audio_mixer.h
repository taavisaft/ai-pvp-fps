#pragma once
#include "audio.h"
#include <SDL.h>
#include <vector>

namespace audioMixer {
extern SDL_AudioDeviceID device;
extern std::vector<float> sounds[SND_COUNT];
extern int stepCount[2];
void SDLCALL render(void*, Uint8* stream, int bytes);
void reset();
void mixMusic(float* out, int frames);
void resetMusic();
void clearMusicTracks();
}
