#include "wolf_ik.h"
#include <cmath>

namespace {
using J = QuadrupedGait;
constexpr float PawPad = .025f;

glm::vec3 rotY(glm::vec3 v, float a) {
    const float c = cosf(a), s = sinf(a);
    return {v.x * c - v.z * s, v.y, v.x * s + v.z * c};
}

glm::vec3 rotZ(glm::vec3 v, float a) {
    const float c = cosf(a), s = sinf(a);
    return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}

glm::vec3 rotX(glm::vec3 v, float a) {
    const float c = cosf(a), s = sinf(a);
    return {v.x, v.y * c - v.z * s, v.y * s + v.z * c};
}

// Analytic 2-bone IK preserving clip bone lengths, pastern vector, and knee/elbow pole.
void solveLegIK(glm::vec3* j, glm::vec3 targetPaw, glm::vec3 clipMeta, glm::vec3 clipPole,
                float len0, float len1) {
    const glm::vec3 hip = j[0];
    const glm::vec3 ankleGoal = targetPaw + clipMeta;
    const glm::vec3 delta = ankleGoal - hip;
    const float dist = glm::length(delta);
    const glm::vec3 axis = dist > 1e-4f ? delta / dist : glm::vec3(0, -1, 0);

    const float minReach = fmaxf(fabsf(len0 - len1) + .005f, (len0 + len1) * .30f);
    const float maxReach = (len0 + len1) * .992f;
    const float reach = glm::clamp(dist, minReach, maxReach);

    glm::vec3 pole = clipPole - axis * glm::dot(axis, clipPole);
    const float pLen = glm::length(pole);
    pole = pLen > 1e-4f ? pole / pLen : glm::vec3(0, 0, 1);

    const float along = (len0 * len0 - len1 * len1 + reach * reach) / (2.f * reach);
    const float out = sqrtf(fmaxf(0.f, len0 * len0 - along * along));

    j[1] = hip + axis * along + pole * out;
    j[2] = hip + axis * reach;
    j[3] = j[2] - clipMeta;
}
}

void applyWolfSteering(glm::vec3* local, float bend, float lean, float lookYaw, float lookPitch) {
    // 1. Head & neck look-at around NeckBase.
    if (fabsf(lookYaw) > 1e-4f || fabsf(lookPitch) > 1e-4f) {
        const glm::vec3 base = local[J::NeckBase];
        auto turnHead = [&](int idx, float share) {
            glm::vec3 d = local[idx] - base;
            d = rotZ(d, lookPitch * share);
            d = rotY(d, lookYaw * share);
            local[idx] = base + d;
        };
        turnHead(J::NeckMid, .45f);
        turnHead(J::Head, .85f);
        turnHead(J::Muzzle, 1.f);
    }

    // 2. Spine turn curvature: front and back swing toward the inside of the turn.
    if (fabsf(bend) > 1e-4f) {
        for (int i = 0; i < J::JointCount; ++i) {
            const float a = glm::clamp(bend * local[i].x * 1.1f, -.45f, .45f);
            local[i] = rotY(local[i], a);
        }
    }

    // 3. Banking lean around +X, stronger on upper body and faded toward paws.
    if (fabsf(lean) > 1e-4f) {
        for (int i = 0; i < J::JointCount; ++i) {
            const float h = glm::clamp(local[i].y / .55f, 0.f, 1.f);
            local[i] = rotX(local[i], lean * h);
        }
    }
}

void adaptWolfToTerrain(WolfIKState& st, float dt, const glm::vec3* local, glm::vec3 root,
                        float headingRad, float airOffset, bool airborne, glm::vec3* worldOut,
                        SurfaceFn surface) {
    const glm::vec3 fwd(cosf(headingRad), 0, sinf(headingRad));
    const glm::vec3 right(-fwd.z, 0, fwd.x);
    const glm::vec3 up(0, 1, 0);

    for (int i = 0; i < J::JointCount; ++i) {
        const glm::vec3 p = local[i];
        worldOut[i] = root + fwd * p.x + up * (p.y + airOffset) + right * p.z;
    }

    const float smooth = dt > 0 ? 1.f - expf(-dt * 14.f) : 1.f;
    if (airborne) {
        st.pelvisDrop += (0.f - st.pelvisDrop) * smooth;
        st.slopePitch += (0.f - st.slopePitch) * smooth;
        st.slopeRoll += (0.f - st.slopeRoll) * smooth;
        for (int i = 0; i < 4; ++i) { st.locked[i] = false; st.lockBlend[i] = 0.f; }
        for (int i = 0; i < J::JointCount; ++i) {
            const float floor = surface(worldOut[i].x, worldOut[i].z, root.y) + PawPad;
            if (worldOut[i].y < floor) worldOut[i].y = floor;
        }
        return;
    }

    // Record clip bone geometry before modifying the torso.
    float clipLift[4]{}, len0[4]{}, len1[4]{};
    glm::vec3 clipMeta[4]{}, clipPole[4]{};
    glm::vec2 pawXZ[4]{};

    for (int leg = 0; leg < 4; ++leg) {
        const int b = J::FrontLeft + 4 * leg;
        clipLift[leg] = fmaxf(0.f, local[b + 3].y - PawPad);
        len0[leg] = glm::length(worldOut[b + 1] - worldOut[b]);
        len1[leg] = glm::length(worldOut[b + 2] - worldOut[b + 1]);
        clipMeta[leg] = worldOut[b + 2] - worldOut[b + 3];

        const glm::vec3 chord = worldOut[b + 2] - worldOut[b];
        const float cLen = glm::length(chord);
        const glm::vec3 axis = cLen > 1e-4f ? chord / cLen : -up;
        const glm::vec3 kneeOff = worldOut[b + 1] - worldOut[b];
        glm::vec3 pole = kneeOff - axis * glm::dot(axis, kneeOff);
        clipPole[leg] = glm::length(pole) > 1e-4f ? glm::normalize(pole) : (leg >= 2 ? fwd : -fwd);

        // Foot-locking: pin XZ while paw is planted in the clip, clamp drift to 12 cm.
        const glm::vec2 rawXZ(worldOut[b + 3].x, worldOut[b + 3].z);
        const bool planted = clipLift[leg] < .026f;
        if (planted && !st.locked[leg]) { st.lockXZ[leg] = rawXZ; st.locked[leg] = true; }
        if (!planted) st.locked[leg] = false;
        const float goalBlend = planted ? 1.f : 0.f;
        st.lockBlend[leg] += (goalBlend - st.lockBlend[leg]) * (dt > 0 ? 1.f - expf(-dt * 24.f) : 1.f);
        glm::vec2 diff = st.lockXZ[leg] - rawXZ;
        const float dLen = glm::length(diff);
        if (dLen > .12f) st.lockXZ[leg] = rawXZ + diff * (.12f / dLen);
        pawXZ[leg] = glm::mix(rawXZ, st.lockXZ[leg], st.lockBlend[leg]);
    }

    // Sample terrain + rock surface height under each paw.
    float g[4]{};
    float minDelta = 0.f;
    for (int i = 0; i < 4; ++i) {
        g[i] = surface(pawXZ[i].x, pawXZ[i].y, root.y);
        minDelta = fminf(minDelta, g[i] - root.y);
    }
    const float avgDelta = .25f * (g[0] + g[1] + g[2] + g[3]) - root.y;
    const float wantDrop = glm::clamp(glm::mix(avgDelta, minDelta, .65f), -.35f, .25f);
    const float wantPitch = glm::clamp(atan2f(.5f * (g[0] + g[1]) - .5f * (g[2] + g[3]), .65f), -.55f, .55f);
    const float wantRoll = glm::clamp(atan2f(.5f * (g[1] + g[3]) - .5f * (g[0] + g[2]), .24f), -.40f, .40f);

    st.pelvisDrop += (wantDrop - st.pelvisDrop) * smooth;
    st.slopePitch += (wantPitch - st.slopePitch) * smooth;
    st.slopeRoll += (wantRoll - st.slopeRoll) * smooth;

    // Tilt torso/hips/shoulders/head/tail to match the ground plane and apply pelvis drop.
    const glm::vec3 pivot = root + up * (st.pelvisDrop + .45f);
    for (int i = 0; i < J::JointCount; ++i) {
        glm::vec3 p = local[i];
        p.y -= .45f;
        p = rotZ(p, st.slopePitch);
        p = rotX(p, -st.slopeRoll);
        worldOut[i] = pivot + fwd * p.x + up * p.y + right * p.z;
    }

    // Rotate clip meta & pole with the slope so ankles stay aligned to the terrain.
    for (int leg = 0; leg < 4; ++leg) {
        const int b = J::FrontLeft + 4 * leg;
        const glm::vec3 targetPaw(pawXZ[leg].x, g[leg] + PawPad + clipLift[leg], pawXZ[leg].y);
        solveLegIK(&worldOut[b], targetPaw, clipMeta[leg], clipPole[leg], len0[leg], len1[leg]);
    }
}
