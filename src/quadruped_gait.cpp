#include "quadruped_gait.h"
#include <cmath>

namespace {
constexpr float Pi = 3.14159265f;
constexpr float PawPad = .025f;
constexpr float Gravity = 9.81f;

float wrap01(float v) { return v - floorf(v); }

float cyclic(const float* s, int n, float phase) {    // samples around a loop
    float f = wrap01(phase) * n;
    int i = int(f) % n;
    float w = f - floorf(f);
    return s[i] + (s[(i + 1) % n] - s[i]) * w;
}

float span(const float* s, int n, float t) {          // samples across [0, 1]
    float f = glm::clamp(t, 0.f, 1.f) * (n - 1);
    int i = glm::min(int(f), n - 2);
    return s[i] + (s[i + 1] - s[i]) * (f - i);
}

// Our leg phase (stance [0, duty)) to the source's phase (stance [0, sourceDuty)).
float remap(float phase, float duty, float sourceDuty) {
    return phase < duty ? phase / duty * sourceDuty
                        : sourceDuty + (phase - duty) / (1.f - duty) * (1.f - sourceDuty);
}
}

template<class F> float QuadrupedGait::profiled(F f, float& share) const {
    float sum = 0;
    share = 0;
    for (int k = 0; k < species->gaitCount && k < 3; ++k)
        if (const GaitProfile* p = species->gaits[k].profile) { sum += weight[k] * f(*p); share += weight[k]; }
    return share > 0 ? sum / share : 0.f;
}

float QuadrupedGait::profileShare() const {
    float share;
    profiled([](const GaitProfile&) { return 0.f; }, share);
    return share;
}

float QuadrupedGait::trunkMotion(int channel) const {
    if (frequency <= 0) return 0.f;
    float share;
    const float phase = legPhase(stride, offsets[0]);    // the profiles start at front-left touchdown
    const float value = profiled([&](const GaitProfile& p) { return cyclic(p.trunk[channel], 16, phase); }, share);
    const float t = glm::clamp(lastSpeed / .6f, 0.f, 1.f);
    return value * share * t * t * (3.f - 2.f * t);
}

float QuadrupedGait::profileTilt(int leg, float& share) const {
    const int row = leg;
    const float phase = frequency > 0 ? phaseNow[leg] : .5f * legDuty(leg);    // standing: mid-stance
    return profiled([&](const GaitProfile& p) {
        return cyclic(p.meta[row], 16, remap(phase, legDuty(leg), p.duty[row]));
    }, share);
}

void QuadrupedGait::profileLeg(int leg, float& side, float& twist, float& share) const {
    const float phase = frequency > 0 ? phaseNow[leg] : .5f * legDuty(leg);
    side = profiled([&](const GaitProfile& p) { return cyclic(p.side[leg], 16, remap(phase, legDuty(leg), p.duty[leg])); }, share);
    twist = profiled([&](const GaitProfile& p) { return cyclic(p.twist[leg], 16, remap(phase, legDuty(leg), p.duty[leg])); }, share);
}

float QuadrupedGait::froude(float speed, float leg) { return speed * speed / (Gravity * leg); }

// Alexander's relative stride length, shared by all quadrupeds via Froude scaling.
float QuadrupedGait::strideLength(float speed, float leg) {
    return leg * 2.3f * powf(fmaxf(froude(speed, leg), 1e-4f), .3f);
}

float QuadrupedGait::legPhase(float s, float offset) { return wrap01(s + offset); }

void QuadrupedGait::reset(const QuadrupedSpecies& s, glm::vec3 root, float heading,
                          GroundFn groundFn, BlockedFn blockedFn) {
    *this = QuadrupedGait{};
    species = &s;
    ground = groundFn;
    blocked = blockedFn;
    legLength = .5f * (s.frontHeight + s.hindHeight);
    for (int i = 0; i < 4; ++i) offsets[i] = s.gaits[0].phase[i];
    duty = s.gaits[0].duty;
    dutyHind = s.gaits[0].dutyHind;
    liftFront = s.gaits[0].lift;
    liftHind = s.gaits[0].liftHind;
    drop = s.gaits[0].drop;
    const float yaw = glm::radians(heading);
    glm::vec3 forward(cosf(yaw), 0, sinf(yaw)), right(-forward.z, 0, forward.x);
    for (int i = 0; i < 4; ++i) {
        glm::vec3 p = neutral(i, root, forward, right);
        feet[i] = {p, p, p, true};
    }
    GaitInput in;
    in.root = root;
    in.heading = heading;
    update(0, in);
}

glm::vec3 QuadrupedGait::neutral(int leg, glm::vec3 root, glm::vec3 forward, glm::vec3 right) const {
    // Standing still and the angry stance (both measured): the clip's resting stagger,
    // right hind paw further back; angry forepaws forward and .2 m out.
    const bool act = species->actions != nullptr;
    const float a = act ? angryNow : 0.f, s = act ? still : 0.f;
    float reach = leg < 2 ? species->bodyHalf : -species->bodyHalf;
    float width = species->trackWidth[leg >= 2];
    if (leg < 2) {
        const float sprint = fminf(1.f, fmaxf(0.f, (fr - 15.f) / 17.f));
        reach += .15f * crouchNow - .07f * sprint * sprint * (3.f - 2.f * sprint);
    }
    if (s > 0) {
        reach = glm::mix(reach, actionChannel(ActionProfile::Glance, ActionProfile::PawF + 2 * leg, 0), s);
        width = glm::mix(width, leg < 2 ? .07f : .1f, s);
    }
    if (a > 0) {
        reach = glm::mix(reach, actionChannel(ActionProfile::Angry, ActionProfile::PawF + 2 * leg, 0), a);
        width = glm::mix(width, leg < 2 ? .2f : .1f, a);
    }
    // In a turn all four paw spots swing round with the spine bend, along the curve
    // of the path (fit to the curve clips).
    const float ca = cosf(bend), sa = sinf(bend);
    const glm::vec3 f2(forward.x * ca - forward.z * sa, 0, forward.z * ca + forward.x * sa), r2(-f2.z, 0, f2.x);
    // At high turning speeds, banking shifts the torso inward relative to the outer paws.
    const float bankShift = -legLength * sinf(lean) * .42f * glm::clamp((lastSpeed - 1.5f) / 2.f, 0.f, 1.f);
    glm::vec3 p = root + f2 * reach + r2 * ((leg % 2 ? width : -width) + bankShift);
    p.y = ground(p.x, p.z) + PawPad;
    return p;
}

// Raibert landing point, nudged off steep or blocked ground.
glm::vec3 QuadrupedGait::place(int leg, glm::vec3 base, glm::vec3 reach) const {
    (void)leg;
    static const float tries[] = {1.f, .75f, 1.2f, .5f, 0.f};
    for (float k : tries) {
        glm::vec3 p = base + reach * k;
        float dx = ground(p.x + .1f, p.z) - ground(p.x - .1f, p.z);
        float dz = ground(p.x, p.z + .1f) - ground(p.x, p.z - .1f);
        if (k > 0 && (fabsf(dx) > .18f || fabsf(dz) > .18f)) continue;
        if (k > 0 && blocked && blocked(p.x, p.z)) continue;
        p.y = ground(p.x, p.z) + PawPad;
        return p;
    }
    return base;
}

void QuadrupedGait::stepGait(float dt, float speed) {
    const QuadrupedSpecies& s = *species;
    fr = froude(speed, legLength);
    if (gait + 1 < s.gaitCount && fr > s.gaits[gait].froudeUp) ++gait;
    else if (gait > 0 && fr < s.gaits[gait].froudeDown) --gait;
    const Gait& g = s.gaits[gait];
    const float blend = dt <= 0 ? 1.f : fminf(1.f, dt * 4.f);
    // Sneak (wolf clip): crouched walking becomes its own slow gait, one paw at a time,
    // each hind paw landing just before the forepaw on its side.
    static const float sneakPhase[4] = {0.f, .5f, .29f, .79f};
    const float sneak = gait == 0 ? crouchNow : 0.f;
    // Slow walk (wolf clip, 0.5 m/s): long unhurried strides, paws down longer, the hind
    // paws landing at their own times; it fades into the walk by 1.1 m/s.
    static const float slowPhase[4] = {0.f, .49f, .14f, .65f};
    const float t = glm::clamp((speed - .5f) / .6f, 0.f, 1.f);
    if (dt > 0) speedChange += ((speed - gaitSpeed) / dt - speedChange) * fminf(1.f, dt * 4.f);
    gaitSpeed = speed;
    const float steady = (1.f - glm::clamp(fabsf(speedChange) / .8f, 0.f, 1.f)) * glm::clamp((speed - .2f) / .25f, 0.f, 1.f);
    slowNow = gait == 0 ? (1.f - t * t * (3.f - 2.f * t)) * (1.f - sneak) * steady : 0.f;
    const float sprint = fminf(1.f, fmaxf(0.f, (fr - 15.f) / 17.f));
    const float s3 = sprint * sprint * (3.f - 2.f * sprint);
    static const float sprintPhase[4] = {0.f, .10f, .40f, .50f};
    for (int i = 0; i < 4; ++i) {
        const float walkPhase = g.phase[i] + remainderf(slowPhase[i] - g.phase[i], 1.f) * slowNow;
        const float goalPhase = sneak > .5f ? sneakPhase[i] : gait == 2 ? g.phase[i] + remainderf(sprintPhase[i] - g.phase[i], 1.f) * s3 : walkPhase;
        offsets[i] = wrap01(offsets[i] + blend * remainderf(goalPhase - offsets[i], 1.f));
    }
    for (int k = 0; k < 3; ++k) weight[k] += ((k == gait ? 1.f : 0.f) - weight[k]) * blend;
    duty += (glm::mix(glm::mix(g.duty, .745f, slowNow), .84f, sneak) - duty) * blend;
    dutyHind += (glm::mix(glm::mix(g.dutyHind, .65f, slowNow), .82f, sneak) - dutyHind) * blend;
    liftFront += (g.lift - liftFront) * blend;
    liftHind += (g.liftHind - liftHind) * blend;
    drop += (g.drop - drop) * blend;
    // Each leg its own measured stance; above gallop speeds, stance shortens into aerial sprint.
    liftFront = liftFront + (.27f - liftFront) * s3;
    for (int i = 0; i < 4; ++i) {
        float share;
        const float measured = profiled([&](const GaitProfile& p) { return p.duty[i]; }, share);
        const float baseDuty = glm::mix(i < 2 ? duty : dutyHind, measured, share * (1.f - sneak) * (1.f - slowNow));
        dutyLeg[i] = glm::mix(baseDuty, .19f, s3 * .85f);
    }
}

void QuadrupedGait::stepFeet(float dt, const GaitInput& in, glm::vec3 forward, glm::vec3 right,
                             float speed) {
    const QuadrupedSpecies& s = *species;
    bool settled = true;
    for (int i = 0; i < 4; ++i) {
        glm::vec3 d = feet[i].pos - neutral(i, in.root, forward, right);
        settled &= feet[i].planted && d.x * d.x + d.z * d.z < .07f * .07f;
    }
    // Moving or turning: Froude stride. Stopped but feet out of place: shuffle steps.
    const float quick = 3.5f * in.urgency;
    const float sneak = gait == 0 ? crouchNow : 0.f;    // sneak: long, slow strides (0.92 m)
    const float omega = glm::radians(in.yawRate);
    const float paceNow = fabsf(omega) > .6f ? fmaxf(speed, fabsf(omega) * s.bodyHalf) : speed;
    const float strideNow = glm::mix(glm::mix(strideLength(paceNow, legLength) * s.strideScale, 1.41f * legLength, slowNow),
                                     1.6f * legLength, sneak);    // slow walk: 0.82 m strides
    if (speed > .05f || fabsf(omega) > .6f)
        frequency = fmaxf(paceNow / strideNow, fmaxf(glm::mix(glm::mix(.9f, .5f, slowNow), .2f, sneak), quick));
    else frequency = (settled && in.urgency <= 0) || in.sit > .01f ? 0.f : fmaxf(1.8f, quick);
    stride = wrap01(stride + frequency * dt);

    const float reachMax = s.hindLeg[0] + s.hindLeg[1] + s.hindLeg[2];
    // Swing height from the gait table, lower when creeping, shuffling or recovering.
    const float lift = glm::mix(glm::clamp(paceNow / 1.2f, .35f, 1.f) * (1.f - .3f * in.crouch), 1.f, sneak)    // sneak: high, deliberate steps
                     * (1.f - .4f * in.urgency);
    const glm::vec3 velocity(in.velocity.x + in.shift.x, 0, in.velocity.z + in.shift.z);
    for (int i = 0; i < 4; ++i) {
        Foot& f = feet[i];
        const glm::vec3 base = neutral(i, in.root, forward, right);
        const float phase = legPhase(stride, offsets[i]);
        swingAmount[i] = 0;
        const float duty = legDuty(i);
        phaseNow[i] = phase;
        loadAmount[i] = frequency > 0 ? (phase < duty ? sinf(phase / duty * Pi) : 0.f) : .6f;
        const glm::vec3 off = f.pos - base;
        const bool home = speed <= .05f && fabsf(omega) <= .6f && f.planted && off.x * off.x + off.z * off.z < .07f * .07f;
        if (frequency <= 0 || phase < duty || home) {
            if (!f.planted) f.pos = f.goal;
            f.planted = true;
            if (glm::length(f.pos - base) > reachMax) f.pos = base;
            continue;
        }
        const float t = (phase - duty) / (1.f - duty);
        if (f.planted) f.start = f.pos;
        f.planted = false;
        const float toLand = (1.f - t) * (1.f - duty) / frequency, lookAhead = toLand + .5f * duty / frequency;
        if (fabsf(omega) > .35f) {
            const float arcShare = glm::mix(.35f, .95f, glm::clamp((fabsf(omega * lookAhead) - .5f) / .8f, 0.f, 1.f));
            const float theta = omega * lookAhead * arcShare, halfTheta = .5f * theta;
            const float chord = fabsf(halfTheta) > 1e-4f ? sinf(halfTheta) / halfTheta : 1.f;
            const glm::vec3 futureRoot = in.root + (forward * cosf(halfTheta) + right * sinf(halfTheta)) * (speed * lookAhead * chord) + in.shift * lookAhead;
            const glm::vec3 futureFwd = forward * cosf(theta) + right * sinf(theta);
            f.goal = place(i, base, neutral(i, futureRoot, futureFwd, {-futureFwd.z, 0, futureFwd.x}) - base);
        } else f.goal = place(i, base, velocity * lookAhead);
        float share;
        const int row = i;
        const float advance = profiled([&](const GaitProfile& g) { return span(g.advance[row], 8, t); }, share);
        const float e = glm::mix(t * t * (3.f - 2.f * t), advance, share);
        const float rise = glm::mix(sinf(t * Pi), profiled([&](const GaitProfile& g) { return span(g.rise[row], 8, t); }, share), share);
        glm::vec3 p = glm::mix(f.start, f.goal, e);
        if (fabsf(omega) > .35f && speed > .1f && fabsf(speed / omega) < 20.f) {
            const glm::vec3 c = in.root + right * (speed / omega);
            const glm::vec2 vs(f.start.x - c.x, f.start.z - c.z), vg(f.goal.x - c.x, f.goal.z - c.z);
            const float a0 = atan2f(vs.y, vs.x), da = remainderf(atan2f(vg.y, vg.x) - a0, 2.f * Pi);
            if (fabsf(da) < 2.6f) {
                const float r = glm::mix(glm::length(vs), glm::length(vg), e), a = a0 + da * e;
                const float w = glm::clamp((fabsf(omega) - .35f) / .65f, 0.f, 1.f);
                p = glm::mix(p, {c.x + cosf(a) * r, p.y, c.z + sinf(a) * r}, w);
            }
        }
        p.y += lift * (i < 2 ? liftFront : liftHind) * s.swingLift[i >= 2] * rise;
        p.y = fmaxf(p.y, ground(p.x, p.z) + PawPad);
        f.pos = p;
        swingAmount[i] = sinf(t * Pi);
    }
}

void QuadrupedGait::update(float dt, const GaitInput& in) {
    const float yaw = glm::radians(in.heading);
    const glm::vec3 forward(cosf(yaw), 0, sinf(yaw)), right(-forward.z, 0, forward.x);
    const float speed = glm::length(glm::vec2(in.velocity.x, in.velocity.z));
    for (int i = 0; i < 4; ++i) hurt[i] = in.hurt[i];
    crouchNow = in.crouch;
    if (in.sit > 0)    // resting: the standing pose under the blend keeps its feet in standing spots
        for (int i = 0; i < 4; ++i) {
            const glm::vec3 p = neutral(i, in.root, forward, right);
            feet[i] = {p, p, p, true};
        }
    stepGait(dt, speed);
    angryNow = in.angry;
    still = 1.f - glm::clamp((speed - .05f) / .35f, 0.f, 1.f);
    burst = fmaxf(actionWeight(in), in.restHit >= 0 ? .6f : 0.f);    // quick moves drive harder
    stepBody(dt, in, forward, right, speed);
    actionTrunk(in, forward);
    stepFeet(dt, in, forward, right, speed);
    actionFeet(in, forward, right);
    for (int i = 0; i < 4; ++i) {
        // A badly hurt paw is held up while standing.
        const float goal = frequency <= 0 && in.sit <= .01f ? glm::clamp((hurt[i] - .5f) / .3f, 0.f, 1.f) : 0.f;
        tuck[i] += (goal - tuck[i]) * (dt > 0 ? fminf(1.f, dt * 4.f) : 1.f);
        solveLeg(i, forward, swingAmount[i], loadAmount[i]);
    }
    stepHead(dt, in, forward, speed);
    actionHead(in, forward, right);
    stepTail(dt, in, speed);
    applyJump(dt, in, forward, right);
    applyStrike(in, forward, right);
    applyRest(dt, in, forward, right);
}
