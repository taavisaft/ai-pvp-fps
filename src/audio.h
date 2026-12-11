#pragma once
#include <cstdint>
#include <glm/vec3.hpp>

// SDL audio device + fixed voice mixer. WAV assets and procedural fallbacks
// are prepared at startup. Client-only.

enum SoundId {
    SND_SHOOT = 0,      // Uzi
    SND_SHOOT_GLOCK,    // Glock 19
    SND_SHOOT_KAR98,    // Kar98k
    SND_STEP,
    SND_DEATH,
    SND_RESPAWN,
    SND_RELOAD,
    SND_DRYFIRE,
    SND_STEP_GRASS_0,
    SND_STEP_GRAVEL_0 = SND_STEP_GRASS_0 + 8,
    SND_WOLF_CALL = SND_STEP_GRAVEL_0 + 8,
    SND_COUNT
};

// Map a weapon id (WeaponId in weapon.h) to its gunshot sound.
SoundId weaponShootSound(uint8_t weaponId);

struct Audio {
    bool init();       // open device, generate sound buffers; false if no audio
    void shutdown();
};

// Start a one-shot sound on a free voice. Safe to call every frame.
void audioPlay(SoundId id, float volume = 1.0f);

// Set the listener pose before queuing world-space sound events.
void audioSetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);
void audioPlayAt(SoundId id, const glm::vec3& source, float gain = 1.0f);

#include "audio_music.h"

constexpr int FOOTSTEP_VARIANTS = 8;
constexpr float POSITIONAL_STEP_RANGE = 32.0f;
enum class StepSurface { Grass, Gravel, Solid };
void audioPlayFootstep(StepSurface surface, float gain);
void audioPlayFootstepAt(StepSurface surface, const glm::vec3& source, float gain);
