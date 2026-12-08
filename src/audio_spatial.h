#pragma once
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <algorithm>
#include <cmath>

inline constexpr int AUDIO_SAMPLE_RATE = 44100;
inline constexpr float AUDIO_EAR_DELAY = .00060f * AUDIO_SAMPLE_RATE;
inline constexpr float AUDIO_TAIL_SAMPLES = AUDIO_EAR_DELAY + 40.0f;
inline constexpr float AUDIO_NOTCH_RADIUS = .86f;

struct AudioListener {
    glm::vec3 position{0}, forward{0,0,-1}, right{1,0,0}, up{0,1,0};
};

struct AudioDirection {
    float gain[2]{1,1}, delay[2]{}, damping[2]{};
    float notchMiddle[2]{}, notchGain[2]{1,1};
};

inline AudioDirection audioDirection(const AudioListener& listener, glm::vec3 source,
                                     float range, float volume) {
    glm::vec3 offset = source - listener.position;
    float distance = glm::length(offset);
    glm::vec3 direction = distance > .001f ? offset / distance : glm::vec3(0);
    float side = std::clamp(glm::dot(direction, listener.right), -1.0f, 1.0f);
    float above = std::clamp(glm::dot(direction, listener.up), -1.0f, 1.0f);
    float behind = std::max(0.0f, -glm::dot(direction, listener.forward));
    float level = volume * std::clamp(1.0f - distance / range, 0.0f, 1.0f);
    AudioDirection out;
    for (int ear = 0; ear < 2; ++ear) {
        float opposite = std::max(0.0f, ear == 0 ? side : -side);
        out.gain[ear] = level * (1.0f - .29f * opposite);
        out.delay[ear] = AUDIO_EAR_DELAY * opposite;
        out.damping[ear] = .58f * behind + .42f * opposite;
        // The pinna notch moves higher as the source rises.
        float hz = 7800.0f + 2400.0f * above - 650.0f * behind - 420.0f * opposite;
        float middle = -2.0f * std::cos(6.283185307f * hz / AUDIO_SAMPLE_RATE);
        out.notchMiddle[ear] = middle;
        out.notchGain[ear] = (1.0f + AUDIO_NOTCH_RADIUS * (middle + AUDIO_NOTCH_RADIUS))
                           / (2.0f + middle);
    }
    return out;
}
