#include "quadruped_ragdoll.h"
#include <cmath>

namespace {
using J = QuadrupedGait;
constexpr int Substeps = 2, Iterations = 6;
constexpr float Gravity = 9.81f;

struct Frame { glm::vec3 o, x, y, z; };

// Torso frame from pelvis, chest and the four hip joints.
Frame torso(const glm::vec3* q) {
    Frame f;
    f.o = (q[J::Pelvis] + q[J::Chest]) * .5f;
    f.x = glm::normalize(q[J::Chest] - q[J::Pelvis]);
    glm::vec3 side = q[J::FrontRight] + q[J::HindRight] - q[J::FrontLeft] - q[J::HindLeft];
    side -= f.x * glm::dot(side, f.x);
    f.z = glm::dot(side, side) > 1e-8f ? glm::normalize(side) : glm::vec3(0, 0, 1);
    f.y = glm::cross(f.z, f.x);
    return f;
}

}

void QuadrupedBody::addLink(const QuadrupedGait& pose, int a, int b, float slackMin, float slackMax) {
    if (linkCount >= int(links.size())) return;    // capacity is fixed: grow `links` with the rig
    float d = glm::length(pose.joints[a] - pose.joints[b]);
    links[linkCount++] = {a, b, d * slackMin, d * slackMax};
}

void QuadrupedBody::reset(const QuadrupedGait& pose, GroundFn groundFn, CollideFn collideFn) {
    *this = QuadrupedBody{};
    ground = groundFn;
    collide = collideFn;
    p = prev = lastPose = pose.joints;

    const float scale = pose.species ? pose.species->mass / 36.f : 1.f;   // tuned on a 36 kg wolf
    size = cbrtf(scale);
    const float mass[5] = {8.f, 9.f, 2.f, 2.5f, 1.f};      // pelvis..muzzle, kg
    const float size[5] = {.11f, .13f, .07f, .07f, .035f};
    for (int i = 0; i < 5; ++i) { inverseMass[i] = 1.f / (mass[i] * scale); radius[i] = size[i]; }
    for (int leg = 0; leg < 4; ++leg)
        for (int k = 0; k < 4; ++k) {
            const float legMass[4] = {2.f, 1.2f, .7f, .4f}, legSize[4] = {.05f, .035f, .03f, .025f};
            inverseMass[J::FrontLeft + 4 * leg + k] = 1.f / (legMass[k] * scale);
            radius[J::FrontLeft + 4 * leg + k] = legSize[k];
        }
    for (int k = 0; k < 4; ++k) { inverseMass[J::Tail + k] = 1.f / (.25f * scale); radius[J::Tail + k] = .03f; }
    const float extraMass[5] = {2.5f, 2.5f, .8f, .8f, 1.5f}, extraSize[5] = {.12f, .12f, .04f, .04f, .07f};
    for (int k = 0; k < 5; ++k) { inverseMass[J::SpineA + k] = 1.f / (extraMass[k] * scale); radius[J::SpineA + k] = extraSize[k]; }
    // Motor limits: the trunk can out-pull gravity about three times over; light
    // limbs swing much harder. Posture springs stiffen toward the paws.
    for (int i = 0; i < N; ++i) { force[i] = 60.f; stiff[i] = 900.f; }
    for (int i : {J::Pelvis, J::Chest, J::SpineA, J::SpineB}) { force[i] = 32.f; stiff[i] = 400.f; }
    for (int i : {J::ScapulaLeft, J::ScapulaRight}) { force[i] = 150.f; stiff[i] = 1500.f; }
    for (int leg = 0; leg < 4; ++leg)
        for (int k = 1; k < 4; ++k) { force[J::FrontLeft + 4 * leg + k] = 250.f + 150.f * k; stiff[J::FrontLeft + 4 * leg + k] = 1800.f + 600.f * k; }
    // Hip and shoulder joints belong to the trunk: hold them firmly so hard-swinging
    // legs cannot rock the pelvis or shoulders (a galloping body otherwise wobbles).
    for (int leg = 0; leg < 4; ++leg) { force[J::FrontLeft + 4 * leg] = 300.f; stiff[J::FrontLeft + 4 * leg] = 2500.f; }

    // Bones first: they double as bullet hit capsules.
    addLink(pose, J::Pelvis, J::Chest, .85f, 1.15f);
    addLink(pose, J::Chest, J::NeckBase);
    addLink(pose, J::NeckBase, J::Head);
    addLink(pose, J::Head, J::Muzzle);
    for (int leg = 0; leg < 4; ++leg) {
        const int b = J::FrontLeft + 4 * leg;
        for (int k = 0; k < 3; ++k) addLink(pose, b + k, b + k + 1);
    }
    for (int k = 0; k < 3; ++k) addLink(pose, J::Tail + k, J::Tail + k + 1);
    addLink(pose, J::Pelvis, J::SpineA, .9f, 1.1f);           // flexing spine
    addLink(pose, J::SpineA, J::SpineB, .9f, 1.1f);
    addLink(pose, J::SpineB, J::Chest, .9f, 1.1f);
    addLink(pose, J::ScapulaLeft, J::FrontLeft);              // shoulder blades
    addLink(pose, J::ScapulaRight, J::FrontRight);
    addLink(pose, J::NeckBase, J::NeckMid);                   // two-piece neck
    addLink(pose, J::NeckMid, J::Head);
    boneCount = linkCount;

    addLink(pose, J::Pelvis, J::Tail);
    for (int leg = 0; leg < 4; ++leg)     // shoulders slide with the blades; hips stay put
        addLink(pose, leg < 2 ? J::Chest : J::Pelvis, J::FrontLeft + 4 * leg, leg < 2 ? .8f : 1.f, leg < 2 ? 1.2f : 1.f);
    addLink(pose, J::FrontLeft, J::FrontRight, .9f, 1.1f);
    addLink(pose, J::HindLeft, J::HindRight);
    const int braces[][2] = {{J::FrontLeft, J::HindLeft}, {J::FrontRight, J::HindRight},
                             {J::FrontLeft, J::HindRight}, {J::FrontRight, J::HindLeft},
                             {J::Pelvis, J::FrontLeft}, {J::Pelvis, J::FrontRight},
                             {J::Chest, J::HindLeft}, {J::Chest, J::HindRight},
                             {J::NeckBase, J::FrontLeft}, {J::NeckBase, J::FrontRight}};
    for (const auto& b : braces) addLink(pose, b[0], b[1], .88f, 1.12f);
    const int spineBraces[][2] = {{J::Pelvis, J::SpineB}, {J::SpineA, J::Chest},
                                  {J::SpineA, J::HindLeft}, {J::SpineA, J::HindRight},
                                  {J::SpineB, J::FrontLeft}, {J::SpineB, J::FrontRight},
                                  {J::ScapulaLeft, J::Chest}, {J::ScapulaRight, J::Chest},
                                  {J::ScapulaLeft, J::SpineB}, {J::ScapulaRight, J::SpineB},
                                  {J::ScapulaLeft, J::NeckBase}, {J::ScapulaRight, J::NeckBase},
                                  {J::ScapulaLeft, J::ScapulaRight}, {J::Chest, J::NeckMid}};
    for (const auto& b : spineBraces) addLink(pose, b[0], b[1], .85f, 1.15f);
    // Hips square to the lower spine: short, nearly rigid braces stop the pelvis rolling.
    addLink(pose, J::SpineA, J::HindLeft, .97f, 1.03f);
    addLink(pose, J::SpineA, J::HindRight, .97f, 1.03f);
    // Joint ranges: legs cannot fold through themselves, neck and tail stay attached.
    for (int leg = 0; leg < 4; ++leg) {
        const int b = J::FrontLeft + 4 * leg;
        float upper = glm::length(pose.joints[b + 1] - pose.joints[b]);
        float lower = glm::length(pose.joints[b + 2] - pose.joints[b + 1]);
        float foot = glm::length(pose.joints[b + 3] - pose.joints[b + 2]);
        float knee = glm::length(pose.joints[b + 2] - pose.joints[b]);
        float paw = glm::length(pose.joints[b + 3] - pose.joints[b]);
        legLength[leg] = upper + lower + foot;
        links[linkCount++] = {b, b + 2, .45f * knee, upper + lower};
        links[linkCount++] = {b, b + 3, .35f * paw, upper + lower + foot};
    }
    addLink(pose, J::Chest, J::Head, .6f, 1.15f);
    addLink(pose, J::Chest, J::Muzzle, .5f, 1.2f);
    addLink(pose, J::Pelvis, J::Tail + 2, .5f, 1.05f);
}

void QuadrupedBody::push(int i, glm::vec3 velocity, float dt) {
    prev[i] -= velocity * (dt / Substeps);
}

void QuadrupedBody::stagger(float keep) {
    if (state == Standing) strength *= keep;
}

void QuadrupedBody::step(float dt, const QuadrupedGait& pose, glm::vec3 planned) {
    stateTime += dt;
    switch (state) {
    case Standing:
        strength = fminf(vigor, strength + dt * 1.4f);
    {
        // Faster plans tolerate more lag before it counts as lost balance.
        const float pace = glm::length(glm::vec2(planned.x, planned.z));
        unsteady = glm::length(offset) > .12f + .03f * pace ? unsteady + dt : 0.f;
        if (strength < .9f && (glm::length(offset) > .45f + .06f * pace || unsteady > .9f)) {
            state = Fallen;
            stateTime = 0;
        }
        break;
    }
    case Fallen:
        strength *= expf(-dt * 8.f);
        if (stateTime > 2.f) { state = Rising; stateTime = 0; }
        break;
    case Rising:
        strength = fminf(vigor, stateTime / 1.2f);
        if (stateTime >= 1.2f) { state = Standing; stateTime = 0; }
        break;
    case Dead: strength = rigor; break;
    }

    // Motors: spring-dampers toward the pose, capped per particle by its force
    // limit times strength. The locomotion part (world target, weight bearing)
    // needs paws on the ground; the posture part works in the torso frame.
    const float h = dt / Substeps;
    const float s2 = strength * strength;
    const float effort = 1.f + 3.f * pose.burst;    // attacks: leap and rear with full effort
    const float kWorld = 220.f * s2 * effort, dWorld = 2.f * sqrtf(220.f * effort) * .9f * strength;
    const Frame target = torso(pose.joints.data());
    const glm::vec3 poseCore = (pose.joints[J::Pelvis] + pose.joints[J::Chest] - lastPose[J::Pelvis] - lastPose[J::Chest]) * .5f;
    const bool jump = glm::dot(poseCore, poseCore) > .25f;    // gait reset: no target velocity
    glm::vec3 planAccel(0);
    float turnBoost = 0.f;
    if (dt > 0 && hasPlanned && !jump) {
        planAccel = (planned - lastPlanned) / dt;
        const float mag = glm::length(planAccel);
        turnBoost = fminf(1.5f, mag / 18.f);    // extra motor headroom for planned high-G turns
        if (mag > 20.f) planAccel *= 20.f / mag;
    }
    lastPlanned = planned;
    hasPlanned = dt > 0 && !jump;
    int contacts = 0;
    for (int leg = 0; leg < 4; ++leg) {
        const glm::vec3& q = p[J::FrontLeft + 4 * leg + 3];
        contacts += q.y <= ground(q.x, q.z) + radius[J::FrontLeft + 4 * leg + 3] + .04f;
    }
    // Gallop paws only brush the ground: keep some drive through short flights.
    const float support = fmaxf(fminf(1.f, .4f + contacts * .3f), pose.burst);
    for (int s = 0; s < Substeps; ++s) {
        // Posture frame: the body's own centre and spine, but the plan's sideways axis,
        // so an unplanned roll (legs dragging one hip down) is pulled back level.
        Frame now = torso(p.data());
        now.z = target.z - now.x * glm::dot(target.z, now.x);
        now.z = glm::dot(now.z, now.z) > 1e-8f ? glm::normalize(now.z) : torso(p.data()).z;
        now.y = glm::cross(now.z, now.x);
        const glm::vec3 coreVel = (p[J::Pelvis] + p[J::Chest] - prev[J::Pelvis] - prev[J::Chest]) * (.5f / h);
        for (int i = 0; i < N; ++i) {
            glm::vec3 v = (p[i] - prev[i]) * (.995f / h);
            glm::vec3 a(0, -Gravity, 0);
            if (!limp[i] && dt > 0) {
                const glm::vec3 poseVel = jump ? glm::vec3(0) : (pose.joints[i] - lastPose[i]) / dt;
                glm::vec3 d = pose.joints[i] - target.o;
                glm::vec3 posture = now.o + now.x * glm::dot(d, target.x) + now.y * glm::dot(d, target.y)
                                  + now.z * glm::dot(d, target.z);
                glm::vec3 drive = (pose.joints[i] - p[i]) * kWorld + (poseVel - v) * dWorld;
                drive.x *= support;
                drive.z *= support;
                drive += planAccel * (support * strength * .75f);
                drive.y += Gravity * support * strength;      // legs carry the weight
                const float k = stiff[i] * s2, c = 2.f * sqrtf(stiff[i]) * .9f * strength;
                glm::vec3 shape = (posture - p[i]) * k + (coreVel + poseVel - (jump ? glm::vec3(0) : poseCore / dt) - v) * c;
                const bool paw = i >= J::FrontLeft && i < J::Tail && (i - J::FrontLeft) % 4 == 3;
                if (paw && p[i].y <= ground(p[i].x, p[i].z) + radius[i] + .005f) shape.x = shape.z = 0;
                glm::vec3 motor = drive + shape;
                const float most = force[i] * strength * (1.f + 2.5f * pose.burst + turnBoost), size2 = glm::dot(motor, motor);
                if (size2 > most * most) motor *= most / sqrtf(size2);
                a += motor;
            }
            v += a * h;
            prev[i] = p[i];
            p[i] += v * h;
        }
        // Back and hip muscles: hold the pelvis's side-to-side tilt to the plan's,
        // before and after the constraint pass (uneven gallop footfalls otherwise
        // rock the hips far more than a wolf's do).
        auto levelPair = [&](int left, int right, float gain) {
            if (strength <= 0 || dt <= 0) return;
            const float planned = pose.joints[right].y - pose.joints[left].y;
            const float err = (p[right].y - p[left].y - planned) * .5f * gain * strength;
            p[right].y -= err;
            p[left].y += err;
        };
        auto levelHips = [&] {
            levelPair(J::HindLeft, J::HindRight, .8f);
            levelPair(J::FrontLeft, J::FrontRight, .4f);    // shoulders: gentler, the blades move
        };
        levelHips();
        solve();
        levelHips();
    }
    if (dt > 0) {
        glm::vec3 velocity(0);
        float mass = 0;
        for (int i = 0; i < N; ++i) { velocity += (p[i] - prev[i]) / inverseMass[i]; mass += 1.f / inverseMass[i]; }
        glm::vec3 body = capture(p, velocity / (mass * h)), plan = capture(pose.joints, planned);
        offset = {body.x - plan.x, body.z - plan.z};
    }
    lastPose = pose.joints;
}

void QuadrupedBody::solve() {
    for (int it = 0; it < Iterations; ++it) {
        for (int k = 0; k < linkCount; ++k) {
            const Link& l = links[k];
            glm::vec3 d = p[l.b] - p[l.a];
            float len = glm::length(d);
            if (len < 1e-6f) continue;
            float goal = glm::clamp(len, l.min, l.max);
            if (goal == len) continue;
            float w = inverseMass[l.a] + inverseMass[l.b];
            glm::vec3 fix = d * ((len - goal) / (len * w));
            p[l.a] += fix * inverseMass[l.a];
            p[l.b] -= fix * inverseMass[l.b];
        }
        for (int i = 0; i < N; ++i) {
            if (collide) collide(p[i], radius[i]);
            float floor = ground(p[i].x, p[i].z) + radius[i];
            if (p[i].y >= floor) continue;
            p[i].y = floor;
            prev[i].x += (p[i].x - prev[i].x) * .5f;    // ground friction
            prev[i].z += (p[i].z - prev[i].z) * .5f;
        }
        solveHinges();
        solveSelf();
    }
}

glm::vec3 QuadrupedBody::centre() const {
    glm::vec3 sum(0);
    float mass = 0;
    for (int i = 0; i < N; ++i) { sum += p[i] / inverseMass[i]; mass += 1.f / inverseMass[i]; }
    return sum / mass;
}

void QuadrupedBody::leash(glm::vec3& root, const QuadrupedGait& pose, float slack) const {
    glm::vec3 drift = (p[J::Pelvis] + p[J::Chest] - pose.joints[J::Pelvis] - pose.joints[J::Chest]) * .5f;
    drift.y = 0;
    const float len = glm::length(drift);
    if (len > slack) root += drift * (1.f - slack / len);
}

float QuadrupedBody::heading() const {
    glm::vec3 d = p[J::Chest] - p[J::Pelvis];
    return glm::degrees(atan2f(d.z, d.x));
}

// Capture point: where the centre of mass would come to rest as an inverted pendulum.
glm::vec3 QuadrupedBody::capture(const std::array<glm::vec3, N>& at, glm::vec3 velocity) const {
    glm::vec3 c(0);
    float mass = 0;
    for (int i = 0; i < N; ++i) { c += at[i] / inverseMass[i]; mass += 1.f / inverseMass[i]; }
    c /= mass;
    const float lead = sqrtf(fmaxf(c.y - ground(c.x, c.z), .05f) / Gravity);
    return c + glm::vec3(velocity.x, 0, velocity.z) * lead;
}

