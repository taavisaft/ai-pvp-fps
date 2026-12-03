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

// Clip-free procedural jump / pounce: coiled gather -> hind-drive launch pitch ->
// ballistic flight with forelimb reach and hind tuck -> forepaw-first landing.
void QuadrupedGait::applyJump(float, const GaitInput& in, glm::vec3 forward, glm::vec3 right) {
    if (in.jump <= 0.f) return;
    constexpr float Pi = 3.14159265f;
    const QuadrupedSpecies& s = *species;
    const glm::vec3 up(0, 1, 0);
    const float t = glm::clamp(in.jump, 0.f, 1.f);
    const float w = smooth(0.f, .08f, t) * (1.f - smooth(.92f, 1.f, t));
    if (w <= 0.f) return;
    const float u = glm::clamp((t - .22f) / .62f, 0.f, 1.f);
    const float air = in.jumpHeight > 0.f ? 4.f * u * (1.f - u) * in.jumpHeight
                                          : fmaxf(0.f, in.root.y - ground(in.root.x, in.root.z));
    const float gather = sinf(glm::clamp(t / .26f, 0.f, 1.f) * Pi);
    const float launch = sinf(glm::clamp((t - .18f) / .34f, 0.f, 1.f) * Pi);
    const float flight = smooth(.22f, .36f, t) * (1.f - smooth(.74f, .88f, t));
    const float land = sinf(glm::clamp((t - .78f) / .22f, 0.f, 1.f) * Pi);
    burst = fmaxf(burst, smooth(.15f, .32f, t) * (1.f - smooth(.86f, 1.f, t)));

    const glm::vec3 chestOff = up * (w * (air - .16f * gather + .12f * launch - .11f * land))
                             + forward * (w * (.05f * flight - .04f * gather));
    const glm::vec3 pelvisOff = up * (w * (air - .20f * gather - .06f * launch + .06f * flight * smooth(.4f, .75f, t) - .06f * land))
                              + forward * (w * (-.05f * flight + .03f * gather));
    for (int j : {int(Chest), int(ScapulaLeft), int(ScapulaRight), int(FrontLeft), int(FrontRight), int(NeckBase)})
        joints[j] += chestOff;
    for (int j : {int(Pelvis), int(HindLeft), int(HindRight)})
        joints[j] += pelvisOff;
    joints[SpineA] += glm::mix(pelvisOff, chestOff, s.spineAt[0]) - up * (.02f * flight * w);
    joints[SpineB] += glm::mix(pelvisOff, chestOff, s.spineAt[1]) - up * (.02f * flight * w);

    const float prevShape = legShape;
    legShape = 0.f;
    for (int i = 0; i < 4; ++i) {
        const bool hind = i >= 2;
        const float side = (i % 2 ? 1.f : -1.f) * glm::mix(s.trackWidth[hind], .09f, w);
        glm::vec3 target = feet[i].pos;
        if (!hind) {
            const float reachF = s.bodyHalf + .36f * flight - .05f * gather;
            target = glm::vec3(in.root.x, 0, in.root.z) + forward * reachF + right * side;
            const float g = ground(target.x, target.z) + PawPad;
            target.y = g + fmaxf(0.f, air + .16f * launch - .04f * smooth(.55f, .82f, t) - .02f * (1.f - flight));
            if (in.hasAim && flight > .05f) {
                const glm::vec3 claw = in.aim + right * (i % 2 ? .07f : -.07f) - up * .08f;
                target = glm::mix(target, claw, .28f * flight);
                target.y = fmaxf(target.y, ground(target.x, target.z) + PawPad);
            }
            feet[i].planted = t < .22f || t > .80f;
        } else {
            const float tuckH = smooth(.45f, .82f, t);
            const float reachF = -s.bodyHalf - .12f * launch - .20f * launch * (1.f - tuckH) + .24f * tuckH * flight;
            target = glm::vec3(in.root.x, 0, in.root.z) + forward * reachF + right * side;
            const float g = ground(target.x, target.z) + PawPad;
            const float lift = smooth(.30f, .44f, t) * (1.f - smooth(.80f, .90f, t));
            target.y = g + fmaxf(0.f, (air + .12f * flight) * lift);
            feet[i].planted = t < .32f || t > .86f;
        }
        feet[i].pos = feet[i].goal = glm::mix(feet[i].pos, target, w);
        solveLeg(i, forward, flight, feet[i].planted ? .8f : 0.f);
    }
    legShape = prevShape;

    // Stabilize head and reach toward bite aim / landing trajectory.
    const glm::vec3 base = joints[NeckBase];
    const glm::vec3 lookAt = in.hasAim ? in.aim : in.hasGaze ? in.gaze : base + forward * 1.2f + up * (.15f * launch - .18f * land);
    glm::vec3 d = lookAt - base;
    const float len = glm::length(d);
    if (len > 1e-4f) {
        d /= len;
        const glm::vec3 headWant = base + glm::normalize(d + up * (.12f * (1.f - flight))) * s.neck;
        const glm::vec3 muzzleWant = headWant + d * (s.head + s.muzzle);
        const float aimW = w * (.5f + .45f * fmaxf(flight, launch));
        joints[Head] = glm::mix(joints[Head] + chestOff, headWant, aimW);
        joints[Muzzle] = glm::mix(joints[Muzzle] + chestOff, muzzleWant, aimW);
        joints[NeckMid] = (base + joints[Head]) * .5f + up * .012f;
    }
    for (int k = 0; k < 4; ++k) joints[Tail + k] += pelvisOff + up * (.03f * k * flight * w);
}

// Clip-free procedural 3D bite-strike: coils back onto haunches, snaps chest and
// muzzle toward any 3D `aim` height/angle (rearing forepaws for high targets), then recoils.
void QuadrupedGait::applyStrike(const GaitInput& in, glm::vec3 forward, glm::vec3 right) {
    if (in.strike <= 0.f) return;
    constexpr float Pi = 3.14159265f;
    const QuadrupedSpecies& s = *species;
    const glm::vec3 up(0, 1, 0);
    const float t = glm::clamp(in.strike, 0.f, 1.f);
    const float w = smooth(0.f, .08f, t) * (1.f - smooth(.90f, 1.f, t));
    if (w <= 0.f) return;
    const float coil = sinf(glm::clamp(t / .26f, 0.f, 1.f) * Pi);
    const float snap = sinf(glm::clamp((t - .18f) / .48f, 0.f, 1.f) * Pi);
    burst = fmaxf(burst, snap);
    const float g = ground(in.root.x, in.root.z);
    const glm::vec3 target = in.hasAim ? in.aim : glm::vec3(in.root.x, g + .75f, in.root.z) + forward * 1.1f;
    const float high = glm::clamp((target.y - (g + .55f)) / .45f, 0.f, 1.f);

    const glm::vec3 chestOff = forward * (w * (.24f * snap - .07f * coil))
                             + up * (w * ((.08f + .26f * high) * snap - .08f * coil));
    const glm::vec3 pelvisOff = forward * (w * (.10f * snap - .03f * coil))
                              + up * (w * (-.06f * coil - .05f * high * snap));
    for (int j : {int(Chest), int(ScapulaLeft), int(ScapulaRight), int(FrontLeft), int(FrontRight), int(NeckBase)})
        joints[j] += chestOff;
    for (int j : {int(Pelvis), int(HindLeft), int(HindRight)})
        joints[j] += pelvisOff;
    joints[SpineA] += glm::mix(pelvisOff, chestOff, s.spineAt[0]);
    joints[SpineB] += glm::mix(pelvisOff, chestOff, s.spineAt[1]);

    const float prevShape = legShape;
    legShape = 0.f;
    for (int i = 0; i < 4; ++i) {
        if (i < 2) {
            const float side = (i % 2 ? 1.f : -1.f) * .16f;
            glm::vec3 p = glm::vec3(in.root.x, 0, in.root.z) + forward * (s.bodyHalf + .18f * snap - .04f * coil) + right * side;
            const float lift = high > .2f ? (.18f + .16f * high) * snap : .06f * snap;
            p.y = ground(p.x, p.z) + PawPad + lift;
            feet[i].pos = feet[i].goal = glm::mix(feet[i].pos, p, w);
            feet[i].planted = lift < .04f;
        } else feet[i].planted = true;
        solveLeg(i, forward, i < 2 ? snap * high : 0.f, feet[i].planted ? .8f : 0.f);
    }
    legShape = prevShape;

    const glm::vec3 base = joints[NeckBase];
    glm::vec3 d = target - base;
    const float len = glm::length(d);
    if (len > 1e-4f) {
        d /= len;
        const glm::vec3 headWant = base + glm::normalize(d + up * (.15f * (1.f - snap))) * s.neck;
        const glm::vec3 muzzleWant = headWant + d * (s.head + s.muzzle);
        const float aimW = w * (.35f + .65f * snap);
        joints[Head] = glm::mix(joints[Head] + chestOff, headWant, aimW);
        joints[Muzzle] = glm::mix(joints[Muzzle] + chestOff, muzzleWant, aimW);
        joints[NeckMid] = (base + joints[Head]) * .5f + up * .012f;
    }
    for (int k = 0; k < 4; ++k) joints[Tail + k] += pelvisOff;
}
