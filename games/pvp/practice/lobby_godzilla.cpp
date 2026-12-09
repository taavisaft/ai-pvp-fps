#include "animal_models.h"
#include "lobby_godzilla.h"
#include "renderer.h"
#include "skinned_animal_model.h"
#include "terrain.h"
#include <cmath>

namespace {
constexpr int BONE_COUNT = 22;
constexpr float PI = 3.14159265f;

// Patrol loop in the open valley field east of the lobby road (roadX ~ 230..265).
constexpr float LOOP_CX = 335.0f;
constexpr float LOOP_CZ = 90.0f;
constexpr float LOOP_RX = 42.0f;
constexpr float LOOP_RZ = 135.0f;
constexpr float WALK_SPEED = 4.8f;      // m/s heavy kaiju march
constexpr float STRIDE_FREQ = 1.35f;    // rad/s (~4.65 s per full L+R stride)

glm::vec3 rotY(glm::vec3 v, float rad) {
    float c = cosf(rad), s = sinf(rad);
    return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

glm::vec3 rotX(glm::vec3 v, float rad) {
    float c = cosf(rad), s = sinf(rad);
    return {v.x, v.y * c - v.z * s, v.y * s + v.z * c};
}

glm::vec3 rotZ(glm::vec3 v, float rad) {
    float c = cosf(rad), s = sinf(rad);
    return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}
} // namespace

void LobbyGodzilla::reset() {
    pathAngle = -0.35f;
    stridePhase = 0.0f;
    animTime = 0.0f;
    pos.x = LOOP_CX + LOOP_RX * cosf(pathAngle);
    pos.z = LOOP_CZ + LOOP_RZ * sinf(pathAngle);
    pos.y = terrainHeight(pos.x, pos.z);
    float dx = -LOOP_RX * sinf(pathAngle);
    float dz = LOOP_RZ * cosf(pathAngle);
    yawDeg = glm::degrees(atan2f(dx, dz));
}

void LobbyGodzilla::tick(float dt) {
    animTime += dt;
    stridePhase += dt * STRIDE_FREQ;
    if (stridePhase > 2.0f * PI) stridePhase -= 2.0f * PI;

    float dx = -LOOP_RX * sinf(pathAngle);
    float dz = LOOP_RZ * cosf(pathAngle);
    float arcSpeed = hypotf(dx, dz);
    if (arcSpeed > 1e-3f) pathAngle += (WALK_SPEED / arcSpeed) * dt;
    if (pathAngle > 2.0f * PI) pathAngle -= 2.0f * PI;

    pos.x = LOOP_CX + LOOP_RX * cosf(pathAngle);
    pos.z = LOOP_CZ + LOOP_RZ * sinf(pathAngle);
    float targetY = terrainHeight(pos.x, pos.z);
    pos.y += (targetY - pos.y) * fminf(1.0f, dt * 3.0f);

    float ndx = -LOOP_RX * sinf(pathAngle);
    float ndz = LOOP_RZ * cosf(pathAngle);
    yawDeg = glm::degrees(atan2f(ndx, ndz));
}

void LobbyGodzilla::draw(Renderer& r, const Frustum& frustum) const {
    if (!gAnimalModels.godzilla.available() || gAnimalModels.godzilla.boneCount() != BONE_COUNT) return;
    if (!frustum.sphereVisible(pos + glm::vec3(0.0f, 36.0f, 0.0f), 175.0f)) return;

    using Span = SkinnedAnimalModel::Span;
    const SkinnedAnimalModel& m = gAnimalModels.godzilla;

    Span pose[BONE_COUNT];
    glm::vec3 side[BONE_COUNT];
    for (int i = 0; i < BONE_COUNT; ++i) {
        pose[i] = m.rest(i);
        side[i] = {1.0f, 0.0f, 0.0f};
    }

    // Heavy bipedal gait: pelvis bob, lateral weight shift, subtle twist
    float sinP = sinf(stridePhase);
    float bob = -1.6f * fabsf(sinP);
    float sway = 2.2f * sinP;
    float pelvisYaw = glm::radians(3.5f * sinP);
    float pelvisRoll = glm::radians(2.2f * sinP);
    float breath = sinf(animTime * 0.7f);

    auto bodyTransform = [&](glm::vec3 p, float yawMul, float pitchRad) {
        glm::vec3 base = m.rest(0)[0];
        glm::vec3 d = p - base;
        d = rotX(d, pitchRad);
        d = rotZ(d, pelvisRoll * 0.6f);
        d = rotY(d, pelvisYaw * yawMul);
        return base + d + glm::vec3(sway, bob, 0.0f);
    };

    // Spine chain (0 Pelvis, 1 Torso, 2 Neck)
    glm::vec3 p0 = bodyTransform(m.rest(0)[0], 1.0f, glm::radians(1.0f * breath));
    glm::vec3 p1 = bodyTransform(m.rest(0)[1], 0.5f, glm::radians(1.5f * breath));
    glm::vec3 p2 = bodyTransform(m.rest(1)[1], -0.2f, glm::radians(2.0f * breath));
    float headScan = glm::radians(9.0f * sinf(animTime * 0.32f));
    glm::vec3 neckVec = rotY(m.rest(2)[1] - m.rest(2)[0], headScan * 0.45f);
    glm::vec3 p3 = p2 + rotX(neckVec, glm::radians(1.5f * breath));

    pose[0] = {p0, p1};
    pose[1] = {p1, p2};
    pose[2] = {p2, p3};
    side[0] = rotY({1, 0, 0}, pelvisYaw);
    side[1] = rotY({1, 0, 0}, pelvisYaw * 0.3f);
    side[2] = rotY({1, 0, 0}, headScan * 0.45f);

    // Head (3) and Jaw (4)
    glm::vec3 headVec = rotY(m.rest(3)[1] - m.rest(3)[0], headScan);
    pose[3] = {p3, p3 + headVec};
    side[3] = rotY({1, 0, 0}, headScan);

    glm::vec3 jawOffset = rotY(m.rest(4)[0] - m.rest(3)[0], headScan);
    glm::vec3 jawPivot = p3 + jawOffset;
    float jawOpen = glm::radians(4.0f + 9.0f * (0.5f + 0.5f * sinf(animTime * 0.55f)));
    glm::vec3 jawVec = rotY(rotX(m.rest(4)[1] - m.rest(4)[0], jawOpen), headScan);
    pose[4] = {jawPivot, jawPivot + jawVec};
    side[4] = side[3];

    // Iconic tiny arms (5 ArmL, 6 ArmR) attached to upper torso
    for (int a = 5; a <= 6; ++a) {
        float dir = (a == 5) ? 1.0f : -1.0f;
        glm::vec3 sh = bodyTransform(m.rest(a)[0], -0.2f, glm::radians(1.5f * breath));
        glm::vec3 armVec = rotX(m.rest(a)[1] - m.rest(a)[0], glm::radians(4.0f * sinP * dir));
        pose[a] = {sh, sh + armVec};
        side[a] = side[1];
    }

    // Bipedal legs (Left: 7,8,9; Right: 10,11,12)
    auto poseLeg = [&](int thighIdx, float legPhase) {
        float swing = sinf(legPhase);
        float lift = fmaxf(0.0f, cosf(legPhase));
        float liftSmooth = lift * lift * (3.0f - 2.0f * lift);

        glm::vec3 hip = bodyTransform(m.rest(thighIdx)[0], 0.85f, 0.0f);
        glm::vec3 kneeRest = m.rest(thighIdx)[1];
        glm::vec3 footRest = m.rest(thighIdx + 1)[1];
        glm::vec3 toeRest = m.rest(thighIdx + 2)[1];

        // Foot strides forward/back and lifts heavily off ground during swing
        float strideZ = 7.5f * swing;
        float footLiftY = 4.2f * liftSmooth;
        glm::vec3 foot = {footRest.x + sway * 0.25f, footRest.y + footLiftY, footRest.z + strideZ};

        // Knee drives forward on swing and tracks mid-height
        glm::vec3 knee = {
            kneeRest.x + sway * 0.55f,
            kneeRest.y + bob * 0.45f + 2.2f * liftSmooth,
            kneeRest.z + strideZ * 0.55f + 1.4f * liftSmooth
        };

        // Toe pitches slightly down when lifted, flat when planted
        glm::vec3 toeRel = rotX(toeRest - footRest, glm::radians(12.0f * liftSmooth));
        glm::vec3 toe = foot + toeRel;

        pose[thighIdx] = {hip, knee};
        pose[thighIdx + 1] = {knee, foot};
        pose[thighIdx + 2] = {foot, toe};
        side[thighIdx] = side[0];
        side[thighIdx + 1] = side[0];
        side[thighIdx + 2] = side[0];
    };
    poseLeg(7, stridePhase);
    poseLeg(10, stridePhase + PI);

    // 9-segment trailing tail (13..21) flowing smoothly from pelvis into a travelling wave
    glm::vec3 tailCur = bodyTransform(m.rest(13)[0], 1.0f, 0.0f);
    for (int k = 0; k < 9; ++k) {
        int b = 13 + k;
        float frac = float(k) / 8.0f;
        float waveYaw = pelvisYaw * (1.0f - frac) +
                        glm::radians(14.0f * frac * sinf(stridePhase - k * 0.55f));
        float wavePitch = glm::radians(3.5f * frac * cosf(stridePhase - k * 0.45f));
        glm::vec3 restSeg = m.rest(b)[1] - m.rest(b)[0];
        glm::vec3 seg = rotY(rotX(restSeg, wavePitch), waveYaw);
        pose[b] = {tailCur, tailCur + seg};
        side[b] = rotY({1.0f, 0.0f, 0.0f}, waveYaw);
        tailCur += seg;
    }

    // Transform all 22 spans from model space into world space
    float yawRad = glm::radians(yawDeg);
    for (int i = 0; i < BONE_COUNT; ++i) {
        pose[i][0] = pos + rotY(pose[i][0], yawRad);
        pose[i][1] = pos + rotY(pose[i][1], yawRad);
        side[i] = rotY(side[i], yawRad);
    }

    gAnimalModels.godzilla.draw(r, pose, side);
}
