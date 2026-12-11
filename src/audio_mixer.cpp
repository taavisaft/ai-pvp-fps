#include "audio_mixer.h"
#include "audio_spatial.h"
#include <algorithm>

namespace {
constexpr int MAX_VOICE = 16;
constexpr float SHOT_RANGE = 60.0f;

struct PinnaFilter {
    float state1 = 0, state2 = 0;

    float process(float sample, float middle, float gain) {
        constexpr float radius = AUDIO_NOTCH_RADIUS;
        const float input = sample * gain;
        const float output = input + state1;
        state1 = middle * (input - radius * output) + state2;
        state2 = input - radius * radius * output;
        return output;
    }
};

struct Voice {
    const float* data = nullptr;
    int len = 0;
    float pos = 0, rate = 1, volume = 0, range = 0;
    glm::vec3 source{0};
    AudioDirection direction;
    PinnaFilter pinna[2];
    float low[2]{};
    bool active = false;
};

AudioListener listener;
Voice voices[MAX_VOICE];

float sampleAt(const Voice& voice, float at) {
    if (at < 0 || at >= voice.len) return 0;
    int a = int(at);
    float next = a+1 < voice.len ? voice.data[a+1] : voice.data[a];
    return voice.data[a] + (next-voice.data[a])*(at-a);
}

void mixSpatial(Voice& voice, float* out, int frames) {
    const AudioDirection target = audioDirection(listener, voice.source, voice.range, voice.volume);
    auto& direction = voice.direction;
    const float end = voice.len + AUDIO_TAIL_SAMPLES * voice.rate;
    for (int i=0; i<frames && voice.pos<end; ++i, voice.pos+=voice.rate) {
        // Smooth changes in arrival time and level as the listener turns.
        constexpr float blend = .012f;
        for (int ear=0; ear<2; ++ear) {
            direction.gain[ear] += (target.gain[ear]-direction.gain[ear])*blend;
            direction.delay[ear] += (target.delay[ear]-direction.delay[ear])*blend;
            direction.damping[ear] += (target.damping[ear]-direction.damping[ear])*blend;
            direction.notchMiddle[ear] += (target.notchMiddle[ear]-direction.notchMiddle[ear])*blend;
            direction.notchGain[ear] += (target.notchGain[ear]-direction.notchGain[ear])*blend;
            float at = voice.pos - direction.delay[ear]*voice.rate;
            float direct = sampleAt(voice, at);
            float signal = voice.pinna[ear].process(direct, direction.notchMiddle[ear], direction.notchGain[ear]);
            signal = .10f*direct + .90f*signal;
            voice.low[ear] += (signal-voice.low[ear])*.24f;
            signal += (voice.low[ear]-signal)*direction.damping[ear];
            out[2*i+ear] += signal * direction.gain[ear];
        }
    }
    if (voice.pos >= end) voice.active = false;
}

int priority(float range) {
    return range == 0 ? 2 : range == POSITIONAL_STEP_RANGE ? 0 : 1;
}

void playBuffer(SoundId id, float volume, float rate, glm::vec3 source = {}, float range = 0) {
    using namespace audioMixer;
    if (!device || id < 0 || id >= SND_COUNT || sounds[id].empty()) return;
    if (range > 0) {
        glm::vec3 offset = source - listener.position;
        const float reach = .92f * range;
        if (!(glm::dot(offset, offset) < reach*reach)) return;
    }

    SDL_LockAudioDevice(device);
    Voice* slot = nullptr;
    for (auto& voice : voices) {
        if (!voice.active) { slot = &voice; break; }
    }
    if (!slot) {
        const int requested = priority(range);
        for (auto& voice : voices) {
            int current = priority(voice.range);
            if (current > requested) continue;
            if (!slot || current < priority(slot->range) ||
                (current == priority(slot->range) && voice.pos > slot->pos)) slot = &voice;
        }
        if (!slot) { SDL_UnlockAudioDevice(device); return; }
    }
    *slot = Voice{};
    slot->data = sounds[id].data();
    slot->len = int(sounds[id].size());
    slot->rate = rate;
    slot->volume = volume;
    slot->range = range;
    slot->source = source;
    if (range > 0) slot->direction = audioDirection(listener, source, range, volume);
    slot->active = true;
    SDL_UnlockAudioDevice(device);
}

void playStep(StepSurface surface, float gain, glm::vec3 source, float range) {
    if (surface == StepSurface::Solid) {
        playBuffer(SND_STEP, gain, 1.0f, source, range);
        return;
    }
    static uint32_t state = 0x6d2b79f5u;
    static int previous[2] = {-1, -1};
    state ^= state << 13; state ^= state >> 17; state ^= state << 5;
    int material = surface == StepSurface::Gravel ? 1 : 0;
    int count = audioMixer::stepCount[material];
    if (!audioMixer::device || count == 0) return;
    int variant = count == 1 ? 0 : int(state % (count-1));
    if (count > 1 && previous[material] >= 0 && previous[material] < count &&
        variant >= previous[material]) ++variant;
    previous[material] = variant;
    float variation = float((state >> 8) & 255u)/255.0f;
    SoundId id = SoundId((material ? SND_STEP_GRAVEL_0 : SND_STEP_GRASS_0)+variant);
    playBuffer(id, gain*(.92f+variation*.08f), .97f+variation*.06f, source, range);
}
}

void SDLCALL audioMixer::render(void*, Uint8* stream, int bytes) {
    auto* out = reinterpret_cast<float*>(stream);
    const int frames = bytes / (2 * int(sizeof(float)));
    SDL_memset(stream, 0, bytes);
    for (auto& voice : voices) {
        if (!voice.active) continue;
        if (voice.range > 0) {
            mixSpatial(voice, out, frames);
            continue;
        }
        for (int i=0; i<frames && voice.pos<voice.len; ++i, voice.pos+=voice.rate) {
            float sample = sampleAt(voice, voice.pos)*voice.volume;
            out[2*i] += sample;
            out[2*i+1] += sample;
        }
        if (voice.pos >= voice.len) voice.active = false;
    }
    mixMusic(out, frames);
    for (int i=0; i<frames*2; ++i) out[i] = std::clamp(out[i], -1.0f, 1.0f);
}

void audioMixer::reset() {
    for (auto& voice : voices) voice = {};
    listener = {};
    resetMusic();
}

void audioSetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up) {
    if (!audioMixer::device) return;
    const glm::vec3 right = glm::normalize(glm::cross(forward, up));
    SDL_LockAudioDevice(audioMixer::device);
    listener = {position, forward, right, glm::cross(right, forward)};
    SDL_UnlockAudioDevice(audioMixer::device);
}

void audioPlay(SoundId id, float volume) { playBuffer(id, volume, 1.0f); }

void audioPlayAt(SoundId id, const glm::vec3& source, float gain) {
    playBuffer(id, gain, 1.0f, source, SHOT_RANGE);
}

void audioPlayFootstep(StepSurface surface, float gain) { playStep(surface, gain, {}, 0); }

void audioPlayFootstepAt(StepSurface surface, const glm::vec3& source, float gain) {
    playStep(surface, gain, source, POSITIONAL_STEP_RANGE);
}
