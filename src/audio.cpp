#include "audio.h"
#include "weapon.h"
#include "audio_mixer.h"
#include "audio_spatial.h"
#include "footstep_sound.h"
#include <SDL.h>
#include <vector>
#include <cmath>
#include <cstdlib>

namespace audioMixer {
SDL_AudioDeviceID device = 0;
std::vector<float> sounds[SND_COUNT];
int stepCount[2]{};
}

namespace {
constexpr int SR = AUDIO_SAMPLE_RATE;

float randf() { return (float)rand() / (float)RAND_MAX; }
float noise() { return randf() * 2.0f - 1.0f; }

// --- synthesis ------------------------------------------------------------

std::vector<float> makeBuffer(float seconds) {
    return std::vector<float>((size_t)(seconds * SR), 0.0f);
}

// Punchy gunshot: noise burst + low thump, fast decay, one-pole low-pass.
void genShoot(std::vector<float>& b) {
    b = makeBuffer(0.18f);
    float lp = 0.0f;
    for (size_t i = 0; i < b.size(); i++) {
        float t   = (float)i / SR;
        float env = expf(-t * 24.0f);
        lp += (noise() - lp) * 0.5f;                 // soften the hiss
        float thump = sinf(2.0f * (float)M_PI * 95.0f * t) * expf(-t * 32.0f);
        b[i] = (lp * 0.7f + thump * 0.5f) * env * 0.7f;
    }
}

void genRifle(std::vector<float>& b) {
    b = makeBuffer(0.42f);
    float lp = 0.0f;
    for (size_t i = 0; i < b.size(); ++i) {
        float t = (float)i / SR;
        lp += (noise() - lp) * 0.3f;
        float crack = noise() * expf(-t * 55.0f);
        float body = sinf(2.0f * (float)M_PI * 72.0f * t) * expf(-t * 12.0f);
        b[i] = (crack * 0.45f + lp * expf(-t * 9.0f) * 0.3f + body * 0.45f) * 0.8f;
    }
}

// Soft low thud.
void genStep(std::vector<float>& b) {
    b = makeBuffer(0.08f);
    float lp = 0.0f;
    for (size_t i = 0; i < b.size(); i++) {
        float t   = (float)i / SR;
        float env = expf(-t * 45.0f);
        lp += (noise() - lp) * 0.15f;                // low-frequency
        float body = sinf(2.0f * (float)M_PI * 130.0f * t);
        b[i] = (lp * 0.5f + body * 0.5f) * env * 0.25f;
    }
}

// Descending tone for death.
void genDeath(std::vector<float>& b) {
    b = makeBuffer(0.5f);
    for (size_t i = 0; i < b.size(); i++) {
        float t   = (float)i / SR;
        float f   = 420.0f - 340.0f * (t / 0.5f);
        float env = expf(-t * 4.0f);
        b[i] = sinf(2.0f * (float)M_PI * f * t) * env * 0.4f;
    }
}

// Two mechanical clacks — magazine out, magazine in.
void genReload(std::vector<float>& b) {
    b = makeBuffer(0.35f);
    float lp = 0.0f;
    for (size_t i = 0; i < b.size(); i++) {
        float t  = (float)i / SR;
        float e1 = t >= 0.0f  ? expf(-(t - 0.0f)  * 55.0f) : 0.0f;
        float e2 = t >= 0.16f ? expf(-(t - 0.16f) * 55.0f) : 0.0f;
        lp += (noise() - lp) * 0.4f;
        b[i] = lp * (e1 + e2) * 0.4f;
    }
}

// Short click when the trigger is pulled on an empty magazine.
void genDryFire(std::vector<float>& b) {
    b = makeBuffer(0.04f);
    for (size_t i = 0; i < b.size(); i++) {
        float t = (float)i / SR;
        b[i] = noise() * expf(-t * 120.0f) * 0.3f;
    }
}

// Rising tone for respawn.
void genRespawn(std::vector<float>& b) {
    b = makeBuffer(0.3f);
    for (size_t i = 0; i < b.size(); i++) {
        float t   = (float)i / SR;
        float f   = 200.0f + 320.0f * (t / 0.3f);
        float env = sinf((float)M_PI * (t / 0.3f));  // fade in and out
        b[i] = sinf(2.0f * (float)M_PI * f * t) * env * 0.35f;
    }
}

void genWolfCall(std::vector<float>& b) {
    constexpr float duration = 1.65f;
    constexpr float tau = 2.0f * (float)M_PI;
    b = makeBuffer(duration);
    float phase = 0.0f;
    float previousNoise = 0.0f;
    uint32_t breathSeed = 0xc98e7651u;
    for (size_t i = 0; i < b.size(); ++i) {
        float t = (float)i / SR;
        float u = t / duration;
        float swell = sinf((float)M_PI * u);
        float pitch = 275.0f + 245.0f * swell - 65.0f * u + 9.0f * sinf(tau * 5.2f * t);
        phase += tau * pitch / SR;
        float howl = .62f * sinf(phase) + .23f * sinf(2.0f * phase)
                   + .10f * sinf(3.0f * phase) + .05f * sinf(4.0f * phase);
        breathSeed ^= breathSeed << 13;
        breathSeed ^= breathSeed >> 17;
        breathSeed ^= breathSeed << 5;
        float breath = (float)(breathSeed >> 16) / 32768.0f - 1.0f;
        b[i] = .62f * swell * swell * howl + .20f * swell * (breath - .65f * previousNoise);
        previousNoise = breath;
    }
}

// --- WAV loading ----------------------------------------------------------

// Load a WAV file and convert it to the mixer's format (mono float32 @ SR).
// Returns false if the file is missing or the format can't be converted, so
// callers can fall back to a synthesized buffer.
bool loadWav(const char* path, std::vector<float>& out) {
    SDL_AudioSpec spec{};
    Uint8*        wav  = nullptr;
    Uint32        wlen = 0;
    if (!SDL_LoadWAV(path, &spec, &wav, &wlen)) return false;

    SDL_AudioCVT cvt;
    int r = SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq,
                              AUDIO_F32SYS, 1, SR);
    if (r < 0) { SDL_FreeWAV(wav); return false; }   // unsupported conversion

    int mult = cvt.len_mult > 0 ? cvt.len_mult : 1;
    std::vector<Uint8> buf((size_t)wlen * mult);
    memcpy(buf.data(), wav, wlen);
    SDL_FreeWAV(wav);

    cvt.buf = buf.data();
    cvt.len = (int)wlen;
    if (SDL_ConvertAudio(&cvt) < 0) return false;

    int n = cvt.len_cvt / (int)sizeof(float);
    const float* f = (const float*)buf.data();
    out.assign(f, f + n);
    return true;
}

} // namespace

bool Audio::init() {
    using namespace audioMixer;
    SDL_AudioSpec want{}, have{};
    want.freq     = SR;
    want.format   = AUDIO_F32SYS;
    want.channels = 2;
    want.samples  = 512;
    want.callback = render;

    device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (device == 0) {
        fprintf(stderr, "audio: %s (running silent)\n", SDL_GetError());
        return false;
    }

    // Real recorded gunshots; fall back to the synth if an asset is missing.
    if (!loadWav("sounds/weapons/uzi.wav", sounds[SND_SHOOT]))
        genShoot(sounds[SND_SHOOT]);
    if (!loadWav("sounds/weapons/glock.wav", sounds[SND_SHOOT_GLOCK]))
        genShoot(sounds[SND_SHOOT_GLOCK]);
    genRifle(sounds[SND_SHOOT_KAR98]);
    genStep(sounds[SND_STEP]);
    for (int material = 0; material < 2; ++material) {
        int base = material ? SND_STEP_GRAVEL_0 : SND_STEP_GRASS_0;
        int& count = stepCount[material];
        count = 0;
        for (int variant = 0; variant < FOOTSTEP_VARIANTS; ++variant) {
            char path[128];
            snprintf(path, sizeof(path), "sounds/footsteps/%s_%02d.wav",
                     material ? "gravel" : "grass", variant+1);
            auto& buffer = sounds[base+count];
            if (loadWav(path, buffer) && !buffer.empty()) ++count;
        }
        if (!count) {
            for (int variant = 0; variant < FOOTSTEP_VARIANTS; ++variant)
                buildFootstepFallback(sounds[base+variant], material != 0, variant);
            count = FOOTSTEP_VARIANTS;
        }
    }
    genDeath(sounds[SND_DEATH]);
    genRespawn(sounds[SND_RESPAWN]);
    genReload(sounds[SND_RELOAD]);
    genDryFire(sounds[SND_DRYFIRE]);
    genWolfCall(sounds[SND_WOLF_CALL]);

    SDL_PauseAudioDevice(device, 0);   // start playback
    return true;
}

void Audio::shutdown() {
    if (audioMixer::device) SDL_CloseAudioDevice(audioMixer::device);
    audioMixer::device = 0;
    audioMixer::reset();
    audioMixer::clearMusicTracks();
}

SoundId weaponShootSound(uint8_t weaponId) {
    return weaponId == WEP_KAR98 ? SND_SHOOT_KAR98 :
           weaponId == WEP_GLOCK19 ? SND_SHOOT_GLOCK : SND_SHOOT;
}
