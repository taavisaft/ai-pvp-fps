#include "audio_music.h"
#include "audio_mixer.h"
#include "audio_spatial.h"
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {
struct MusicTrack {
    std::vector<float> pcm; // interleaved stereo (L, R)
    int frames = 0;
};

struct MusicLayer {
    int track = -1;
    int pos = 0;
    float gain = 0.0f;
    float targetGain = 0.0f;
    float gainStep = 0.0f;
    bool loop = true;
    bool stopOnZero = false;
};

MusicTrack gTracks[MUSIC_MAX_TRACKS];
int gTrackCount = 0;
MusicLayer gLayers[MUSIC_MAX_LAYERS];
float gMasterVolume = 1.0f;

float rampStep(float from, float to, float fadeSec) {
    if (fadeSec <= 0.001f) return 0.0f;
    return (to - from) / (fadeSec * float(AUDIO_SAMPLE_RATE));
}

void lockAudio() {
    if (audioMixer::device) SDL_LockAudioDevice(audioMixer::device);
}

void unlockAudio() {
    if (audioMixer::device) SDL_UnlockAudioDevice(audioMixer::device);
}
} // namespace

int audioMusicCreate(const float* stereoFrames, int frameCount) {
    if (!stereoFrames || frameCount <= 0) return -1;
    lockAudio();
    if (gTrackCount >= MUSIC_MAX_TRACKS) { unlockAudio(); return -1; }
    int id = gTrackCount++;
    gTracks[id].pcm.assign(stereoFrames, stereoFrames + size_t(frameCount) * 2);
    gTracks[id].frames = frameCount;
    unlockAudio();
    return id;
}

int audioMusicLoadWav(const char* path) {
    if (!path || !*path) return -1;
    SDL_AudioSpec spec{};
    Uint8* wav = nullptr;
    Uint32 wlen = 0;
    if (!SDL_LoadWAV(path, &spec, &wav, &wlen)) return -1;

    SDL_AudioCVT cvt;
    int r = SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq,
                              AUDIO_F32SYS, 2, AUDIO_SAMPLE_RATE);
    if (r < 0) { SDL_FreeWAV(wav); return -1; }

    int mult = cvt.len_mult > 0 ? cvt.len_mult : 1;
    std::vector<Uint8> buf(size_t(wlen) * mult);
    std::memcpy(buf.data(), wav, wlen);
    SDL_FreeWAV(wav);

    cvt.buf = buf.data();
    cvt.len = int(wlen);
    if (SDL_ConvertAudio(&cvt) < 0) return -1;

    int frames = cvt.len_cvt / (2 * int(sizeof(float)));
    if (frames <= 0) return -1;
    return audioMusicCreate(reinterpret_cast<const float*>(buf.data()), frames);
}

void audioMusicPlay(int layer, int track, float volume, float fadeSec, bool loop) {
    if (layer < 0 || layer >= MUSIC_MAX_LAYERS) return;
    if (track < 0 || track >= gTrackCount || gTracks[track].frames <= 0) return;
    volume = std::clamp(volume, 0.0f, 1.0f);
    lockAudio();
    MusicLayer& l = gLayers[layer];
    l.track = track;
    l.pos = 0;
    l.loop = loop;
    l.stopOnZero = false;
    l.targetGain = volume;
    if (fadeSec <= 0.001f) {
        l.gain = volume;
        l.gainStep = 0.0f;
    } else {
        l.gain = 0.0f;
        l.gainStep = rampStep(0.0f, volume, fadeSec);
    }
    unlockAudio();
}

void audioMusicSetLayerVolume(int layer, float volume, float fadeSec) {
    if (layer < 0 || layer >= MUSIC_MAX_LAYERS) return;
    volume = std::clamp(volume, 0.0f, 1.0f);
    lockAudio();
    MusicLayer& l = gLayers[layer];
    if (l.track >= 0) {
        l.targetGain = volume;
        l.stopOnZero = false;
        if (fadeSec <= 0.001f) {
            l.gain = volume;
            l.gainStep = 0.0f;
        } else {
            l.gainStep = rampStep(l.gain, volume, fadeSec);
        }
    }
    unlockAudio();
}

void audioMusicStopLayer(int layer, float fadeSec) {
    if (layer < 0 || layer >= MUSIC_MAX_LAYERS) return;
    lockAudio();
    MusicLayer& l = gLayers[layer];
    if (l.track >= 0) {
        if (fadeSec <= 0.001f) {
            l = MusicLayer{};
        } else {
            l.targetGain = 0.0f;
            l.gainStep = rampStep(l.gain, 0.0f, fadeSec);
            l.stopOnZero = true;
        }
    }
    unlockAudio();
}

void audioMusicStopAll(float fadeSec) {
    for (int i = 0; i < MUSIC_MAX_LAYERS; ++i) audioMusicStopLayer(i, fadeSec);
}

void audioMusicSetMasterVolume(float volume) {
    lockAudio();
    gMasterVolume = std::clamp(volume, 0.0f, 1.0f);
    unlockAudio();
}

float audioMusicMasterVolume() {
    return gMasterVolume;
}

void audioMixer::mixMusic(float* out, int frames) {
    if (gMasterVolume <= 0.0f) return;
    for (auto& l : gLayers) {
        if (l.track < 0 || l.track >= gTrackCount) continue;
        const MusicTrack& t = gTracks[l.track];
        if (t.frames <= 0) { l.track = -1; continue; }
        const float* pcm = t.pcm.data();
        for (int i = 0; i < frames; ++i) {
            if (l.gainStep != 0.0f) {
                l.gain += l.gainStep;
                if ((l.gainStep > 0.0f && l.gain >= l.targetGain) ||
                    (l.gainStep < 0.0f && l.gain <= l.targetGain)) {
                    l.gain = l.targetGain;
                    l.gainStep = 0.0f;
                    if (l.stopOnZero && l.gain <= 0.0f) {
                        l = MusicLayer{};
                        break;
                    }
                }
            }
            float g = l.gain * gMasterVolume;
            if (g > 0.0f) {
                out[2 * i]     += pcm[2 * l.pos]     * g;
                out[2 * i + 1] += pcm[2 * l.pos + 1] * g;
            }
            if (++l.pos >= t.frames) {
                if (l.loop) {
                    l.pos = 0;
                } else {
                    l = MusicLayer{};
                    break;
                }
            }
        }
    }
}

void audioMixer::resetMusic() {
    for (auto& l : gLayers) l = MusicLayer{};
}

void audioMixer::clearMusicTracks() {
    resetMusic();
    for (int i = 0; i < gTrackCount; ++i) {
        gTracks[i].pcm.clear();
        gTracks[i].frames = 0;
    }
    gTrackCount = 0;
    gMasterVolume = 1.0f;
}
