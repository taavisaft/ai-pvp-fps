#pragma once
#include "quadruped_gait.h"
#include <glm/glm.hpp>

using SurfaceFn = float (*)(float x, float z, float refY);

// Persistent smoothing and foot-lock state for terrain-adaptive clip playback.
struct WolfIKState {
    float pelvisDrop = 0.f;
    float slopePitch = 0.f;
    float slopeRoll = 0.f;
    glm::vec2 lockXZ[4]{};
    float lockBlend[4]{};
    bool locked[4]{};
};

// Applies additive turn curvature, banking lean, and head look-at in local wolf space
// (+X forward, +Y up, +Z right).
void applyWolfSteering(glm::vec3* local, float bend, float lean, float lookYaw, float lookPitch);

// Transforms a local 30-joint pose to world space, adapts pelvis/spine to terrain & rocks,
// locks planted paws in XZ, and solves 2-bone leg IK preserving clip pasterns and knee poles.
void adaptWolfToTerrain(WolfIKState& st, float dt, const glm::vec3* local, glm::vec3 root,
                        float headingRad, float airOffset, bool airborne, glm::vec3* worldOut,
                        SurfaceFn surface);
