#include "practice_prey.h"
#include "animal_path.h"
#include "terrain.h"
#include "tree_scatter.h"
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstdlib>

namespace {
using J = QuadrupedGait;
constexpr float Footprint = .45f;

float ground(float x, float z) { return terrainHeight(x, z); }
glm::vec3 onGround(glm::vec3 p) { return {p.x, terrainHeight(p.x, p.z), p.z}; }
float flatDistance(glm::vec3 a, glm::vec3 b) { return glm::length(glm::vec2(a.x - b.x, a.z - b.z)); }
float approach(float v, float to, float rate) { return v + glm::clamp(to - v, -rate, rate); }

void trunkPush(glm::vec3& p, float radius) {
    gTreeColGrid.forEachNear(p.x, p.z, radius + gTreeTrunkMaxRadius, [&](int i) {
        const TreeCol& t = gTreeCols[i];
        glm::vec2 d(p.x - t.x, p.z - t.z);
        float r = t.r + radius, d2 = glm::dot(d, d);
        if (d2 >= r * r || d2 < 1e-8f) return;
        d *= r / sqrtf(d2);
        p.x = t.x + d.x;
        p.z = t.z + d.y;
    });
}

const int BiteParticles[] = {J::NeckBase, J::Head, J::Chest, J::Pelvis,
                             J::HindLeft + 1, J::HindRight + 1, J::FrontLeft + 1, J::FrontRight + 1};
}

float PracticePrey::random() {
    seed = seed * 1664525u + 1013904223u;
    return float(seed >> 8) / 16777216.f;
}

// Spawns on the first open spot 30-50 m from `at`, facing back toward it.
void PracticePrey::reset(const glm::vec3& at) {
    const glm::vec3 from = at;
    uint32_t keepSeed = seed;
    if (keepSeed == PracticePrey{}.seed) {    // first spawn: a fresh run each time, unless a seed is set
        const char* fixed = getenv("FPS_WOLF_SEED");
        keepSeed ^= fixed ? uint32_t(atoi(fixed)) * 2654435761u : uint32_t(time(nullptr)) * 2654435761u;
    }
    *this = PracticePrey{};
    seed = keepSeed * 747796405u + 1u;
    spawn = from;
    log = getenv("FPS_WOLF_LOG") != nullptr;
    home = onGround(from + glm::vec3(-20.f, 0, 30.f));
    const float start = random() * 6.2831853f;
    for (int ring = 0, found = 0; ring < 5 && !found; ++ring)
        for (int k = 0; k < 12 && !found; ++k) {
            float a = start + k * .5235988f, r = 30.f + 5.f * ring;
            glm::vec3 p = onGround(from + glm::vec3(cosf(a), 0, sinf(a)) * r);
            int clear = 0;
            for (int d = 0; d < 8; ++d)
                clear += animalClearPath(p, onGround(p + glm::vec3(cosf(d * .785f), 0, sinf(d * .785f)) * 8.f), Footprint);
            if (clear >= 7) { home = p; found = 1; }
        }
    root = target = home;
    heading = glm::degrees(atan2f(from.z - home.z, from.x - home.x));
    gait.reset(deerSpecies(), root, heading, ground);
    body.reset(gait, ground, trunkPush);
    if (log) printf("[deer] home %.1f, %.1f\n", home.x, home.z);
}

bool PracticePrey::pickGraze() {
    float a = random() * 6.2831853f, r = 1.5f + 3.f * random();
    glm::vec3 p = root + glm::vec3(cosf(a), 0, sinf(a)) * r;
    if (flatDistance(p, home) > 15.f) p = home;
    p = onGround(p);
    if (!animalClearPath(root, p, Footprint)) return false;
    target = p;
    return true;
}

int PracticePrey::biteable(glm::vec3 at, float reach) const {
    if (!alive()) return -1;
    int best = -1;
    float nearest = reach;
    for (int i : BiteParticles) {
        float d = glm::length(body.p[i] - at);
        if (d < nearest) { nearest = d; best = i; }
    }
    return best;
}

glm::vec3 PracticePrey::nearestPart(glm::vec3 at) const {
    glm::vec3 best = body.p[BiteParticles[0]];
    for (int i : BiteParticles)
        if (glm::length(body.p[i] - at) < glm::length(best - at)) best = body.p[i];
    return best;
}

void PracticePrey::bitten(int particle) {
    released();
    bite = particle;
    body.limp[particle] = true;
    if (particle >= J::FrontLeft && particle < J::Tail) {   // a held leg hangs below the grip
        const int paw = J::FrontLeft + 4 * ((particle - J::FrontLeft) / 4) + 3;
        for (int i = particle; i <= paw; ++i) body.limp[i] = true;
    }
    part = particle == J::NeckBase || particle == J::Head ? Throat
         : particle == J::Chest || particle == J::Pelvis ? Trunk : Leg;
    mode = Flee;
    if (log) printf("[deer] bitten (%s)\n", part == Throat ? "throat" : part == Trunk ? "trunk" : "leg");
}

void PracticePrey::tick(float dt, glm::vec3 threat, bool chased) {
    const glm::vec3 before = root;
    clock = fmodf(clock + dt, 600.f);
    if (!alive()) {
        deadTime += dt;
        body.step(dt, gait);
        moved = glm::vec3(0);
        if (deadTime > 25.f) reset(spawn);
        return;
    }
    // Bleeding: bites drain health; vigor caps the body's strength.
    if (bite >= 0) health -= dt * (part == Throat ? .14f : part == Trunk ? .06f : .04f);
    body.vigor = glm::clamp(health * 1.4f, 0.f, 1.f);
    if (health <= 0) {
        body.kill();
        mode = Down;
        if (log) printf("[deer] dead\n");
        return;
    }
    if (body.state == QuadrupedBody::Fallen) { body.step(dt, gait); return; }
    if (body.state == QuadrupedBody::Rising && body.stateTime < dt * 1.5f) {
        root = onGround(body.centre());
        heading = body.heading();
        gait.reset(deerSpecies(), root, heading, ground);
    }

    const float danger = flatDistance(threat, root);
    timer -= dt;
    // Senses: noticing builds with nearness, the threat's speed and openness, and where the
    // deer is looking; grazing head-down it sees little but lifts its head now and then.
    const float threatSpeed = dt > 0 ? flatDistance(threat, lastThreat) / dt : 0.f;
    lastThreat = threat;
    scanning = fmaxf(0.f, scanning - dt);
    if ((scan -= dt) <= 0) { scan = 3.f + 5.f * random(); scanning = 1.2f + random(); }
    float rate = 0;
    if (danger < 40.f) {
        const glm::vec3 to = threat - root, ahead(cosf(glm::radians(heading)), 0, sinf(glm::radians(heading)));
        const float facing = glm::dot(ahead, glm::normalize(glm::vec3(to.x, 0, to.z) + glm::vec3(1e-4f, 0, 0)));
        rate = 2.5f * (1.f - danger / 40.f);
        rate *= threatSpeed > 3.f ? 2.f : threatSpeed > 1.2f ? 1.f : threatSpeed < .2f ? .15f    // stillness hides; movement shows
              : glm::mix(1.f, .3f, threatHiding);
        if (!animalClearPath(root, threat, .15f)) rate *= .2f;    // trees in the way
        rate *= facing > -.3f ? 1.f : .5f;                        // behind it: harder to see
        rate *= mode == Graze && scanning <= 0 ? .35f : 1.2f;     // head down grazing
    }
    noticed = glm::clamp(noticed + (rate - .15f) * dt, 0.f, 1.5f);
    if (mode != Flee && (chased || noticed >= 1.f || danger < 5.f)) mode = Flee;
    else if (mode == Graze && noticed > .35f) mode = Alert;
    else if (mode == Alert && noticed < .15f) mode = Graze;
    if (mode == Flee) {
        calm = danger > 45.f && !chased && bite < 0 ? calm + dt : 0.f;
        if (calm > 4.f) { mode = Graze; noticed = .3f; }
    }

    float desired = 0;
    if (mode == Flee) {
        // Away from the threat, swerving every second or so; fatigue slows the run.
        zig -= dt;
        if (zig <= 0) { zig = .7f + random(); timer = (random() - .5f) * 80.f; }
        glm::vec3 away = root - threat;
        float base = glm::degrees(atan2f(away.z, away.x));
        for (int k = 0; k < 6; ++k) {
            float a = glm::radians(base + timer + (k % 2 ? 1.f : -1.f) * 35.f * ((k + 1) / 2));
            glm::vec3 p = onGround(root + glm::vec3(cosf(a), 0, sinf(a)) * 10.f);
            if (animalClearPath(root, p, Footprint)) { target = p; break; }
        }
        stamina = fmaxf(0.f, stamina - dt * (speed > 6.f ? .045f : -.02f));
        desired = (6.f + 5.5f * stamina) * (part == Leg && bite >= 0 ? .6f : 1.f);
        if (bite >= 0) desired = fminf(desired, 4.f);
    } else {
        stamina = fminf(1.f, stamina + dt * .05f);
        if (mode == Graze && (timer <= 0 || flatDistance(target, root) < .3f)) {
            timer = 3.f + 5.f * random();
            if (!pickGraze()) target = root;
        }
        if (mode == Graze) desired = .3f;
        if (mode == Alert) {    // stands and turns to face what it has sensed
            const float want = glm::degrees(atan2f(threat.z - root.z, threat.x - root.x));
            heading = remainderf(heading + glm::clamp(remainderf(want - heading, 360.f), -90.f * dt, 90.f * dt), 360.f);
        }
    }

    const float distance = flatDistance(target, root);
    float yawRate = 0;
    if (distance > .2f && desired > 0) {
        float want = glm::degrees(atan2f(target.z - root.z, target.x - root.x));
        float maxTurn = glm::mix(200.f, 140.f, glm::clamp(speed / 11.f, 0.f, 1.f)) * dt;
        float error = remainderf(want - heading, 360.f);
        float turn = glm::clamp(error, -maxTurn, maxTurn);
        heading = remainderf(heading + turn, 360.f);
        yawRate = turn / dt;
        desired *= glm::clamp(1.f - fabsf(error) / 140.f, .3f, 1.f);
    } else desired = 0;
    speed = approach(speed, desired, (desired > speed ? 7.f : 9.f) * dt);
    const float yaw = glm::radians(heading);
    const glm::vec3 forward(cosf(yaw), 0, sinf(yaw));
    glm::vec3 next = onGround(root + forward * speed * dt);
    if (speed > 0 && !animalClearPath(root, next, Footprint)) speed = 0;
    else root = next;

    // The plan may not run away from the body; held by a predator, even less.
    body.leash(root, gait, bite >= 0 ? .2f : .8f);
    root = onGround(root);

    GaitInput in;
    in.root = root;
    in.velocity = forward * speed;
    in.heading = heading;
    in.yawRate = yawRate;
    in.sniff = mode == Graze ? 1.f : 0.f;
    in.alert = mode == Alert ? 1.f : mode == Flee ? .4f : 0.f;
    in.hasGaze = mode == Alert;
    in.gaze = threat + glm::vec3(0, .5f, 0);
    gait.update(dt, in);
    body.step(dt, gait, in.velocity);
    moved = dt > 0 ? (root - before) / dt : glm::vec3(0);
}
