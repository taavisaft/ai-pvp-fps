#include "quadruped_gait.h"
#include <cmath>

// Angry stance and attacks from measured channels (ActionProfile). The angry stance
// is a held layer weighted by `angry`; an attack plays over it with an ease in and
// out. Each sets trunk heights (the trunk turns rigidly to fit), paw reach and lift,
// and the muzzle target the neck aims at; IK and the physics body do the rest.
namespace {
using A = ActionProfile;
constexpr float PawPad = .025f;

float smooth(float a, float b, float x) {
    const float t = glm::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
}

float QuadrupedGait::actionChannel(int kind, int channel, float t, bool mirror) const {
    if (mirror) {    // left for right: sideways channels flip sign, left and right paws swap
        if (channel == A::Side || channel == A::Turn || channel == A::MuzzleS || channel == A::Roll)
            return -actionChannel(kind, channel, t);
        if (channel >= A::PawF && channel < A::PawF + 8)
            return actionChannel(kind, A::PawF + 2 * (((channel - A::PawF) / 2) ^ 1) + (channel - A::PawF) % 2, t);
        if (channel >= A::PawS && channel < A::PawS + 4) return -actionChannel(kind, A::PawS + ((channel - A::PawS) ^ 1), t);
        if (channel >= A::Leg) {
            const int leg = (channel - A::Leg) / 6, k = (channel - A::Leg) % 6;
            const float v = actionChannel(kind, A::Leg + 6 * (leg ^ 1) + k, t);
            return k % 3 == 2 ? -v : v;
        }
    }
    const float* s = species->actions[kind].channel[channel];
    const float f = glm::clamp(t, 0.f, 1.f) * (A::Samples - 1);
    const int i = glm::min(int(f), A::Samples - 2);
    return s[i] + (s[i + 1] - s[i]) * (f - i);
}

float QuadrupedGait::actionWeight(const GaitInput& in) const {
    if (!species->actions || in.action < 0 || in.action >= A::KindCount) return 0.f;
    const bool dying = in.action == A::DieLeft || in.action == A::DieRight;    // no way back: no ease out
    return smooth(0.f, .1f, in.actionTime) * (dying ? 1.f : 1.f - smooth(.88f, 1.f, in.actionTime));
}

void QuadrupedGait::actionTrunk(const GaitInput& in, glm::vec3 forward) {
    const float a = species->actions ? in.angry : 0.f, w = actionWeight(in);
    if (a <= 0 && w <= 0) return;
    const glm::vec3 up(0, 1, 0);
    const float g = ground(in.root.x, in.root.z);
    auto value = [&](float own, int c) {
        const float v = glm::mix(own, actionChannel(A::Angry, c, 0), a);
        return w > 0 ? glm::mix(v, actionChannel(in.action, c, in.actionTime, in.actionMirror), w) : v;
    };
    const glm::vec3 c0 = (joints[Chest] + joints[Pelvis]) * .5f;
    glm::vec3 u = joints[Chest] - joints[Pelvis];
    const float length = glm::length(u);
    if (length < 1e-4f) return;
    u /= length;
    const float cy = value(joints[Chest].y - g, A::ChestY), py = value(joints[Pelvis].y - g, A::PelvisY);
    const float dy = glm::clamp(cy - py, -.95f * length, .95f * length);
    glm::vec3 flat(u.x, 0, u.z);
    flat = glm::dot(flat, flat) > 1e-6f ? glm::normalize(flat) : forward;
    const glm::vec3 v = glm::normalize(flat * sqrtf(length * length - dy * dy) + up * dy);
    const glm::vec3 c1(c0.x, g + .5f * (cy + py), c0.z);
    glm::vec3 k = glm::cross(u, v);
    const float sine = glm::length(k), cosine = glm::dot(u, v);
    k = sine > 1e-6f ? k / sine : up;
    // Roll about the new axis (+ = right side up): flinches, and the fall onto a side.
    const float roll = -glm::radians(value(0.f, A::Roll)), rc = cosf(roll), rs = sinf(roll);
    for (int j : {int(Pelvis), int(Chest), int(SpineA), int(SpineB), int(ScapulaLeft), int(ScapulaRight),
                  int(FrontLeft), int(FrontRight), int(HindLeft), int(HindRight)}) {
        glm::vec3 p = joints[j] - c0;    // turn the trunk rigidly onto the new axis, then roll it
        p = p * cosine + glm::cross(k, p) * sine + k * glm::dot(k, p) * (1.f - cosine);
        p = p * rc + glm::cross(v, p) * rs + v * glm::dot(v, p) * (1.f - rc);
        joints[j] = c1 + p;
    }
}

void QuadrupedGait::actionFeet(const GaitInput& in, glm::vec3 forward, glm::vec3 right) {
    const float w = actionWeight(in), a = species->actions ? in.angry : 0.f;
    const glm::vec3 c = (joints[Chest] + joints[Pelvis]) * .5f;
    // The measured elbow / knee and wrist / hock: the leg IK bends toward them.
    legShape = fmaxf(w, a);
    if (legShape > 0) {
        const int kind = w > 0 ? in.action : int(A::Angry);
        const float t = w > 0 ? in.actionTime : 0.f;
        const bool m = w > 0 && in.actionMirror;
        const float g = ground(in.root.x, in.root.z);
        auto at = [&](int ch) {
            return glm::vec3(c.x, g, c.z) + forward * actionChannel(kind, ch, t, m) + glm::vec3(0, actionChannel(kind, ch + 1, t, m), 0)
                 + right * actionChannel(kind, ch + 2, t, m);
        };
        for (int i = 0; i < 4; ++i) {
            legBend[i] = at(A::Leg + 6 * i);
            legAnkle[i] = at(A::Leg + 6 * i + 3);
        }
    }
    if (w <= 0) return;
    for (int i = 0; i < 4; ++i) {
        const bool m = in.actionMirror;
        const float reach = actionChannel(in.action, A::PawF + 2 * i, in.actionTime, m);
        const float lift = actionChannel(in.action, A::PawU + 2 * i, in.actionTime, m);
        const float side = actionChannel(in.action, A::PawS + i, in.actionTime, m);    // measured, + = right
        glm::vec3 p = glm::vec3(c.x, 0, c.z) + forward * reach + right * side;
        p.y = ground(p.x, p.z) + PawPad + fmaxf(0.f, lift - PawPad);
        feet[i].pos = glm::mix(feet[i].pos, p, w);
        feet[i].planted = lift < .06f;
    }
}

void QuadrupedGait::actionHead(const GaitInput& in, glm::vec3 forward, glm::vec3 right) {
    const float a = species->actions ? in.angry : 0.f, w = actionWeight(in);
    if (a <= 0 && w <= 0) return;
    const glm::vec3 up(0, 1, 0), c = (joints[Chest] + joints[Pelvis]) * .5f, base = joints[NeckBase];
    const float g = ground(in.root.x, in.root.z), neck = species->neck, skull = species->head + species->muzzle;
    // Neck and skull from the neck root to the muzzle target.
    auto place = [&](int kind, float t, glm::vec3* out) {
        const bool m = kind != A::Angry && in.actionMirror;
        glm::vec3 target = glm::vec3(c.x, g, c.z) + forward * actionChannel(kind, A::MuzzleF, t, m)
                         + up * actionChannel(kind, A::MuzzleU, t, m) + right * actionChannel(kind, A::MuzzleS, t, m);
        if (kind != A::Angry && in.hasAim) target = glm::mix(target, in.aim, .85f);    // bite at what is there
        glm::vec3 d = target - base;
        const float dist = glm::clamp(glm::length(d), fabsf(neck - skull) + .01f, neck + skull - .01f);
        d = glm::normalize(d);
        const float along = (neck * neck - skull * skull + dist * dist) / (2.f * dist);
        glm::vec3 bend = up - d * glm::dot(up, d);
        bend = glm::dot(bend, bend) > 1e-6f ? glm::normalize(bend) : forward;
        // The clips keep the head close to the neck-root-to-muzzle line: a shallow arch.
        out[0] = base + d * along + bend * (.2f * sqrtf(fmaxf(neck * neck - along * along, 0.f)));
        out[1] = out[0] + glm::normalize(base + d * dist - out[0]) * skull;
    };
    glm::vec3 own[2] = {joints[Head], joints[Muzzle]}, pose[2];
    if (a > 0) {
        place(A::Angry, 0, pose);
        for (int k = 0; k < 2; ++k) own[k] = glm::mix(own[k], pose[k], a);
    }
    if (w > 0) {
        place(in.action, in.actionTime, pose);
        for (int k = 0; k < 2; ++k) own[k] = glm::mix(own[k], pose[k], w);
    }
    joints[Head] = own[0];
    joints[Muzzle] = own[1];
    joints[NeckMid] = (base + own[0]) * .5f + up * .012f;
}
