#include "practice_wolf.h"
#include "animal_path.h"
#include "terrain.h"
#include "tree_scatter.h"
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstdlib>

namespace {
constexpr float Footprint = .35f;
constexpr float HomeRadius = 24.f;

float ground(float x, float z) { return terrainHeight(x, z); }

bool trunk(float x, float z) {
    bool hit = false;
    gTreeColGrid.forEachNear(x, z, .1f + gTreeTrunkMaxRadius, [&](int i) {
        const TreeCol& t = gTreeCols[i];
        float dx = t.x - x, dz = t.z - z, r = t.r + .06f;
        hit |= dx * dx + dz * dz < r * r;
    });
    return hit;
}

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

glm::vec3 onGround(glm::vec3 p) { return {p.x, terrainHeight(p.x, p.z), p.z}; }
float flatDistance(glm::vec3 a, glm::vec3 b) { return glm::length(glm::vec2(a.x - b.x, a.z - b.z)); }
float approach(float v, float to, float rate) { return v + glm::clamp(to - v, -rate, rate); }
}

void PracticeWolf::reset(const glm::vec3& at) {
    const glm::vec3 from = at;   // `at` may alias our own spawn
    uint32_t keepSeed = seed;    // choices differ each life and each run (FPS_WOLF_SEED fixes them)
    if (keepSeed == PracticeWolf{}.seed) keepSeed ^= uint32_t(getenv("FPS_WOLF_SEED") ? atoi(getenv("FPS_WOLF_SEED")) : time(nullptr)) * 2654435761u;
    *this = PracticeWolf{};
    seed = keepSeed * 747796405u + 1u;
    spawn = from;
    log = getenv("FPS_WOLF_LOG") != nullptr;
    if (const char* v = getenv("FPS_WOLF_SPEED")) treadmill = glm::clamp(float(atof(v)), 0.f, 14.f);
    // First open spot on rings around the spawn: most directions clear for 6 m.
    home = onGround(from + glm::vec3(4.f, 0, 12.f));
    for (int ring = 0, found = 0; ring < 6 && !found; ++ring)
        for (int k = 0; k < 12 && !found; ++k) {
            float a = k * .5235988f, r = 10.f + 4.f * ring;
            glm::vec3 p = onGround(from + glm::vec3(cosf(a), 0, sinf(a)) * r);
            int clear = 0;
            for (int d = 0; d < 8; ++d)
                clear += animalClearPath(p, onGround(p + glm::vec3(cosf(d * .785f), 0, sinf(d * .785f)) * 6.f), Footprint);
            if (clear >= 7) { home = p; found = 1; }
        }
    root = home;
    if (log) printf("[wolf] home %.1f, %.1f\n", home.x, home.z);
    heading = 200.f;
    look = target = root;
    gait.reset(wolfSpecies(), root, heading, ground, trunk);
    body.reset(gait, ground, trunkPush);
    timer = 2.f;
}

bool PracticeWolf::pickTarget(float minRange, float maxRange) {
    for (int attempt = 0; attempt < 8; ++attempt) {
        float a = random() * 6.2831853f, r = minRange + (maxRange - minRange) * random();
        glm::vec3 p = root + glm::vec3(cosf(a), 0, sinf(a)) * r;
        if (flatDistance(p, home) > HomeRadius) p = home + (p - home) * (HomeRadius / flatDistance(p, home));
        p = onGround(p);
        if (flatDistance(p, root) > 1.5f && animalClearPath(root, p, Footprint)) {
            target = p;
            return true;
        }
    }
    return false;
}

void PracticeWolf::choose(const Player& player) {
    const Mode before = mode;
    const float toPlayer = flatDistance(player.pos, root);
    float roll = random();
    if (toPlayer < 25.f && toPlayer > 7.f && roll < .14f) mode = Stalk;
    else if (toPlayer < 14.f && roll < .26f) mode = Watch;
    else if (roll < .44f) mode = Walk;
    else if (roll < .64f) mode = Trot;
    else if (roll < .76f) mode = Run;
    else if (roll < .86f) mode = Sniff;
    else if (roll < .94f) mode = Rest;
    else mode = Idle;

    bool moving = mode == Walk || mode == Trot || mode == Run;
    if (moving && !pickTarget(mode == Run ? 14.f : 5.f, mode == Run ? 30.f : 16.f)) mode = Idle;
    if (mode == Stalk) target = onGround(player.pos + glm::normalize(root - player.pos) * 5.f);
    if (lie < .02f) lieDown = random() < .6f;    // never mid-way down or up
    perch = !lieDown && random() < .35f;
    timer = mode == Rest ? 10.f + 15.f * random() : mode == Sniff ? 4.f + 4.f * random() : mode == Idle ? 2.f + 3.f * random()
          : mode == Watch ? 3.f + 4.f * random() : 25.f;
    look = root + glm::vec3(cosf(random() * 6.28f), .3f, sinf(random() * 6.28f)) * 6.f;
    if (log && mode != before) printf("[wolf] %s\n", modeName(mode));
}

// Physics outranks behaviour: a fallen wolf lies until it rises where it fell.
bool PracticeWolf::physical(float dt) {
    const QuadrupedBody::State state = body.state;
    if (state != lastState && log) {
        static const char* names[] = {"standing", "fallen", "rising", "dead"};
        printf("[wolf] %s\n", names[state]);
    }
    if (state == QuadrupedBody::Rising && lastState == QuadrupedBody::Fallen) {
        root = onGround(body.centre());
        heading = body.heading();
        speed = 0;
        gait.reset(wolfSpecies(), root, heading, ground, trunk);
        mode = Flee;
        if (!pickTarget(10.f, 20.f)) target = root;
        timer = 6.f;
        sit = lie = 0;
    }
    lastState = state;
    if (state == QuadrupedBody::Dead) {
        deadTime += dt;
        body.step(dt, gait);
        if (deadTime > 12.f) reset(spawn);
        return true;
    }
    if (state != QuadrupedBody::Fallen) return false;
    speed = 0;
    body.step(dt, gait);
    return true;
}

void PracticeWolf::tick(float dt, const Player& player, PracticePrey* preyIn) {
    if (physical(dt)) { release("fallen"); express(dt); return; }
    if (body.state != QuadrupedBody::Standing) release("unsteady");
    hunt(dt, preyIn);
    const float toPlayer = flatDistance(player.pos, root);
    timer -= dt;
    if (treadmill <= 0 && toPlayer < 3.5f && mode != Flee && mode != Stalk && mode != Threat && action < 0) {
        release("player");
        mode = Flee;
        target = onGround(root + glm::normalize(root - player.pos + glm::vec3(.01f, 0, 0)) * 12.f);
        if (!animalClearPath(root, target, Footprint) && !pickTarget(8.f, 16.f)) target = root;
        timer = 6.f;
        if (log) printf("[wolf] flee\n");
    }

    float desired = 0;
    switch (mode) {
    case Walk: desired = 1.15f; break;
    case Trot: desired = 2.7f; break;
    case Run: desired = 9.f; break;
    case Flee: desired = 6.5f; break;
    case Stalk: desired = .55f; break;
    case Sniff: desired = .25f; break;
    case Hunt: desired = huntPace; break;    // set by the hunt tactic
    case Chase: desired = 12.5f; break;
    case Lunge: desired = 13.f; break;
    case Feed: desired = .2f; break;
    default: break;
    }
    const bool travelling = mode == Walk || mode == Trot || mode == Run || mode == Flee || mode == Stalk;
    const bool hunting = mode >= Hunt && mode <= Feed;
    if (mode == Sniff && timer > 0 && random() < dt * .5f) {
        float a = glm::radians(heading + (random() - .5f) * 120.f);
        target = onGround(root + glm::vec3(cosf(a), 0, sinf(a)) * 1.5f);
    }
    if (body.state == QuadrupedBody::Rising) desired = 0;
    const float distance = flatDistance(target, root);
    if (travelling && !hunting && distance < .5f) timer = 0;
    if (treadmill > 0) {
        float a = atan2f(root.z - home.z, root.x - home.x) + .7f;
        target = onGround(home + glm::vec3(cosf(a), 0, sinf(a)) * 5.f);
        mode = Trot;
        desired = treadmill;
        timer = 1.f;
    }
    if (timer <= 0 && !hunting) choose(player);
    settle(dt, desired);

    // Steering: turn rate drops as speed rises, slow for sharp turns and arrival.
    const float before = heading;
    if (mode == Hold) {
        // Braced on the grip: face it and dig in backwards. The bite link and the
        // force-limited motors decide who drags whom.
        const glm::vec3 grip = prey->body.p[bite];
        float want = glm::degrees(atan2f(grip.z - root.z, grip.x - root.x));
        heading = remainderf(heading + glm::clamp(remainderf(want - heading, 360.f), -200.f * dt, 200.f * dt), 360.f);
        desired = -1.f;
    } else if (distance > .2f && desired > 0) {
        const glm::vec3 aim = route(dt);    // the target, or a clear point around what blocks it
        float want = glm::degrees(atan2f(aim.z - root.z, aim.x - root.x));
        float maxTurn = glm::mix(220.f, 110.f, glm::clamp(speed / 9.f, 0.f, 1.f)) * dt;
        float error = remainderf(want - heading, 360.f);
        heading = remainderf(heading + glm::clamp(error, -maxTurn, maxTurn), 360.f);
        desired *= glm::clamp(1.f - fabsf(error) / 120.f, .25f, 1.f);
        if (treadmill <= 0 && mode != Chase && mode != Lunge) desired = fminf(desired, distance * 1.3f + .2f);
    } else desired = 0;
    yawRate = dt > 0 ? remainderf(heading - before, 360.f) / dt : 0;
    const float lastSpeed = speed;
    speed = approach(speed, desired, (mode == Hold ? 25.f : desired > speed ? 6.f : 10.f) * dt);

    // Look ahead; if the way is blocked, swing toward the nearest open direction.
    if ((speed > .5f || desired > 0) && mode != Hold) {    // also when stopped against something
        const float look = fmaxf(1.f, speed * .3f), yaw0 = glm::radians(heading);
        if (!animalClearPath(root, onGround(root + glm::vec3(cosf(yaw0), 0, sinf(yaw0)) * look), Footprint))
            for (float off : {35.f, -35.f, 70.f, -70.f, 110.f, -110.f}) {
                const float a = glm::radians(heading + off);
                if (!animalClearPath(root, onGround(root + glm::vec3(cosf(a), 0, sinf(a)) * look), Footprint)) continue;
                heading = remainderf(heading + glm::clamp(off, -300.f * dt, 300.f * dt), 360.f);
                break;
            }
    }
    const float yaw = glm::radians(heading);
    const glm::vec3 forward(cosf(yaw), 0, sinf(yaw));
    glm::vec3 next = onGround(root + forward * speed * dt);
    if ((speed > 0 || mode == Hold) && !animalClearPath(root, next, Footprint)) {
        speed = 0;
        timer = 0;
    } else root = next;
    attack(dt, player);

    const bool seesPlayer = toPlayer < 16.f && mode != Run && mode != Sniff;
    const bool creeping = mode == Stalk || (mode == Hunt && speed < 1.5f);
    crouch = approach(crouch, creeping ? 1.f : mode == Hold ? .5f : 0.f, dt * 2.f);
    sniff = approach(sniff, mode == Sniff || mode == Feed ? 1.f : 0.f, dt * 2.5f);
    alert = approach(alert, mode == Watch || mode == Flee ? 1.f : seesPlayer ? .3f : 0.f, dt * 2.f);
    express(dt);

    // Recovery step: unplanned momentum picks a support point under the body's
    // capture point; the root walks there and the feet step quickly. One step
    // at a time, so the correction cannot feed on itself.
    glm::vec3 stepVelocity(0);
    const glm::vec2 offset = body.captureOffset();
    // Planned turns and speed changes make the body trail the plan; allow for that lag.
    const float load = dt > 0 ? glm::length(glm::vec2(speed * glm::radians(yawRate), (speed - lastSpeed) / dt)) : 0.f;
    strain = fmaxf(load, strain - dt * 25.f);
    const float trigger = fminf((body.strength < .95f ? .15f : .25f) + .04f * speed, .35f)    // skip gait sway
                          + fminf(.03f * strain, .4f);
    if (body.state == QuadrupedBody::Standing && mode != Hold && action < 0 && !jumping && sit < .01f && stepTime <= 0 && glm::length(offset) > trigger) {
        glm::vec2 m = offset * fminf(1.f, .5f / glm::length(offset));
        glm::vec3 to = onGround(root + glm::vec3(m.x, 0, m.y));
        if (animalClearPath(root, to, Footprint)) {
            stepTarget = to;
            stepTime = .35f;
            if (log) printf("[wolf] recovery step %.2f m\n", glm::length(m));
        }
    }
    if (stepTime > 0) {
        stepTime -= dt;
        glm::vec3 d = stepTarget - root;
        d.y = 0;
        const float reach = glm::length(d), most = 2.5f * dt;
        glm::vec3 move = reach > most ? d * (most / reach) : d;
        root = onGround(root + move);
        stepVelocity = move / dt;
    }

    GaitInput in;
    in.root = root;
    in.velocity = (action >= 0 || jumping) ? actionVelocity : forward * speed;
    in.shift = stepVelocity;
    in.urgency = stepTime > 0 ? 1.f : 0.f;
    in.heading = heading;
    in.yawRate = yawRate;
    in.crouch = crouch;
    in.sniff = sniff;
    in.alert = alert;
    stateInput(in);
    const bool onPrey = prey && (mode == Hunt || mode == Chase || mode == Lunge || mode == Hold);
    in.hasGaze = onPrey || seesPlayer || mode == Idle;
    in.gaze = onPrey ? (bite >= 0 ? prey->body.p[bite] : prey->body.p[QuadrupedGait::Chest])
            : seesPlayer ? player.pos + glm::vec3(0, 1.5f, 0) : look;
    gait.update(dt, in);
    if (log && gait.gait != lastGait)
        printf("[wolf] gait %s (%.1f m/s, Fr %.2f)\n", wolfSpecies().gaits[gait.gait].name, speed, gait.fr);
    lastGait = gait.gait;
    body.step(dt, gait, in.velocity + in.shift);
    if (mode == Hold && bite >= 0) {
        // The bite joins both bodies; each drags the other by mass and motor.
        biteRest = fmaxf(.04f, biteRest - dt * 1.5f);    // jaws close onto the grip
        float stretch = QuadrupedBody::couple(body, QuadrupedGait::Muzzle, prey->body, bite, biteRest);
        if (stretch > .5f) release("torn loose");
    }
    if (prey) QuadrupedBody::bump(body, prey->body);
    const glm::vec3 held = root;
    body.leash(root, gait, mode == Hold ? .25f : .8f);    // dragged: the plan follows the body
    root = onGround(root);
    if (mode != Hold && !animalClearPath(held, root, Footprint)) root = held;    // never into ground it cannot walk
}
