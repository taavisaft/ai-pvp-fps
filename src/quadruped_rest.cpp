#include "quadruped_gait.h"
#include <cmath>

namespace {
float smooth(float a, float b, float x) {
    const float t = glm::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
float span9(const float* v, float t, int stride = 1) {
    const float f = glm::clamp(t, 0.f, 1.f) * 8.f;
    const int i = glm::min(int(f), 7);
    return v[i * stride] + (v[(i + 1) * stride] - v[i * stride]) * (f - i);
}
}

// Sit and lie: the joints move from where they are to the species' measured rest
// poses along the paths the transition clips take (each joint's own timing and bow),
// lying down by way of sitting. The physics body follows these targets.
void QuadrupedGait::applyRest(float dt, const GaitInput& in, glm::vec3 forward, glm::vec3 right) {
    if (in.sit > lastSit + 1e-6f) sitting = true;
    else if (in.sit < lastSit - 1e-6f) sitting = false;
    if (in.lie > lastLie + 1e-6f) lying = true;
    else if (in.lie < lastLie - 1e-6f) lying = false;
    lastSit = in.sit;
    lastLie = in.lie;
    if (!species->rest || in.sit <= 0) { restClock = 0; return; }
    restClock = fmodf(restClock + dt, 600.f);
    const glm::vec3 up(0, 1, 0);
    const float breath = .006f * sinf(restClock * 2.f * 3.14159265f * .45f);
    const float groundY = ground(in.root.x, in.root.z);
    auto world = [&](const float* p) {
        return glm::vec3(in.root.x, groundY, in.root.z) + forward * p[0] + up * p[1] + right * p[2];
    };
    // Joint j part way (t) through clip move m, from a to b.
    auto travel = [&](int m, int j, float t, glm::vec3 a, glm::vec3 b) {
        if (!species->restMoves) return glm::mix(a, b, t * t * (3.f - 2.f * t));
        const RestMove& move = species->restMoves[m];
        const float* bow = move.path[j][0];
        return a + (b - a) * span9(move.progress[j], t)
               + forward * span9(bow, t, 3) + up * span9(bow + 1, t, 3) + right * span9(bow + 2, t, 3);
    };
    enum { SitDown, SitUp, LieDown, LieUp, HitSit, HitLie, DieSit, DieLie, StandLie, LieStand };
    const bool down = in.lie > .5f;
    // Direct stand <-> lie: forequarters fold down first (sphinx) / push up first
    // when sit and lie advance together, instead of passing through an upright sit.
    const bool directLie = in.lie > .02f && in.sit < .98f && in.sitUp <= 0.f && in.restHit < 0;
    for (int j = 0; j < JointCount; ++j) {
        glm::vec3 sat = world(species->rest[0][j]);
        const glm::vec3 lain = world(species->rest[1][j]);
        if (in.sitUp > 0) sat = glm::mix(sat, world(species->rest[2][j]), in.sitUp);    // up on the haunches
        glm::vec3 rest = sat;
        if (in.lieDirect) rest = lain;    // stand <-> lie in one move: the sit layer below carries it
        else if (in.lie > 0) rest = lying ? travel(LieDown, j, in.lie, sat, lain) : travel(LieUp, j, 1.f - in.lie, lain, sat);
        const bool trunk = j == Chest || j == SpineA || j == SpineB || j == ScapulaLeft || j == ScapulaRight;
        if (trunk) rest.y += breath;
        // Shot while resting: the measured flinch (out from the pose and back), or the
        // fall from the pose into the clip's dead pose.
        if (in.restHit == 0) rest = travel(down ? HitLie : HitSit, j, in.restHitTime, rest, rest);
        else if (in.restHit == 1) rest = travel(down ? DieLie : DieSit, j, in.restHitTime, rest, world(species->rest[down ? 4 : 3][j]));
        if (directLie) {
            burst = fmaxf(burst, .35f);
            const bool front = j == Chest || j == NeckBase || j == NeckMid || j == Head || j == Muzzle
                            || j == SpineB || j == ScapulaLeft || j == ScapulaRight
                            || (j >= FrontLeft && j < HindLeft);
            const float u = glm::clamp(.5f * (in.sit + in.lie), 0.f, 1.f);
            // Forequarters lead both ways: chest folds down first, and pushes up first on rising.
            const float phase = lying ? (front ? smooth(0.f, .74f, u) : smooth(.22f, .96f, u))
                                      : (front ? smooth(.32f, 1.f, u) : smooth(0.f, .72f, u));
            rest = glm::mix(joints[j], lain + glm::vec3(0, trunk ? breath : 0.f, 0), phase);
        } else if (in.sit < 1.f)
            rest = sitting ? travel(in.lieDirect ? StandLie : SitDown, j, in.sit, joints[j], rest)
                           : travel(in.lieDirect ? LieStand : SitUp, j, 1.f - in.sit, rest, joints[j]);
        joints[j] = rest;
    }

    // Watching while resting: neck, head and muzzle swing round the neck root toward
    // the gaze (the turn stepHead already eased), lifting the head off the paws.
    const float settled = smooth(.25f, 1.f, in.sit);
    if (looking > .01f && in.restHit < 0) {
        const glm::vec3 root = joints[NeckBase], d = joints[Muzzle] - root;
        const float restYaw = atan2f(glm::dot(d, right), glm::dot(d, forward));
        const float restPitch = atan2f(d.y, glm::length(glm::vec2(glm::dot(d, forward), glm::dot(d, right))));
        const float yaw = remainderf(lookYaw - restYaw, 6.2831853f) * looking * settled;
        const float lift = glm::clamp(lookPitch - restPitch, 0.f, .6f) * .6f * looking * settled;
        auto swing = [&](int j, glm::vec3 pivot, float share) {
            glm::vec3 v = joints[j] - pivot;
            const glm::vec3 side = glm::normalize(glm::cross(glm::vec3(v.x, 0, v.z) + forward * 1e-4f, up));
            const float a = lift * share;    // raise about the neck's own side axis, then turn
            v = v * cosf(a) + glm::cross(side, v) * sinf(a) + side * glm::dot(side, v) * (1.f - cosf(a));
            const float b = yaw * share;
            v = glm::vec3(v.x * cosf(b) - v.z * sinf(b), v.y, v.z * cosf(b) + v.x * sinf(b));
            joints[j] = pivot + v;
        };
        // Mostly bent near the head, as standing: lower neck 12%, upper neck 57%, head the rest.
        for (int j : {int(NeckMid), int(Head), int(Muzzle)}) swing(j, root, .12f);
        const glm::vec3 mid = joints[NeckMid];
        for (int j : {int(Head), int(Muzzle)}) swing(j, mid, .45f);
        swing(Muzzle, joints[Head], .43f);
    }
    for (int i = 0; i < 4; ++i) {    // feet stay where the paws were set down
        feet[i].pos = feet[i].goal = joints[FrontLeft + 4 * i + 3];
        feet[i].planted = true;
    }
}
