#include "player_wolf.h"
#include "animal_path.h"
#include "map.h"
#include "terrain.h"
#include "tree_scatter.h"
#include "wolf_render.h"
#include <cmath>

namespace {
constexpr float Footprint = .35f;
constexpr float SneakSpeed = .6f, TrotSpeed = 2.8f, SprintSpeed = 11.f;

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

// Out of map boxes standing in the body's way, along the axis of least overlap.
void boxPush(glm::vec3& p) {
    const float y = terrainHeight(p.x, p.z);
    for (int i = 0; i < gMapBoxCount; ++i) {
        if (i >= gNatureFenceFirst && i < gNatureFenceFirst + gNatureFenceCount) continue;    // the walls below
        const Box& b = gMapBoxes[i];
        if (b.center.y + b.half.y < y + .15f || b.center.y - b.half.y > y + .9f) continue;
        const float dx = b.half.x + Footprint - fabsf(p.x - b.center.x);
        const float dz = b.half.z + Footprint - fabsf(p.z - b.center.z);
        if (dx <= 0 || dz <= 0) continue;
        if (dx < dz) p.x += p.x > b.center.x ? dx : -dx;
        else p.z += p.z > b.center.z ? dz : -dz;
    }
    if (gNatureFenceCount > 0)
        for (const auto& w : NATURE_FENCE_WALLS) {
            const float dx = w[2] + Footprint - fabsf(p.x - w[0]), dz = w[3] + Footprint - fabsf(p.z - w[1]);
            if (dx <= 0 || dz <= 0) continue;
            if (dx < dz) p.x += p.x > w[0] ? dx : -dx;
            else p.z += p.z > w[1] ? dz : -dz;
        }
}

// Where a move from `from` toward `to` ends: pushed out of boxes and trunks, so
// the wolf slides along them. False when the arena edge or the pond blocks it.
bool moveTo(glm::vec3 from, glm::vec3& to) {
    boxPush(to);
    trunkPush(to, Footprint);
    to = onGround(to);
    return animalClearPath(from, to, Footprint, false);
}
float approach(float v, float to, float rate) { return v + glm::clamp(to - v, -rate, rate); }
}

void PlayerWolf::reset(glm::vec3 at, float headingDegrees) {
    *this = PlayerWolf{};
    root = onGround(at);
    heading = headingDegrees;
    gait.reset(wolfSpecies(), root, heading, ground, trunk);
    body.reset(gait, ground, trunkPush);
}

glm::vec3 PlayerWolf::focus() const {
    return (body.p[QuadrupedGait::Pelvis] + body.p[QuadrupedGait::Chest]) * .5f;
}

const char* PlayerWolf::gaitName() const { return wolfSpecies().gaits[gait.gait].name; }

void PlayerWolf::draw(Renderer& r) const { drawWolfBody(r, body.p.data(), jaw, ears); }

// Turn toward the wished direction (slower turns at speed), then move; slide
// along whatever blocks the way.
void PlayerWolf::travel(float dt, const WolfControl& c) {
    const bool moving = glm::dot(c.wish, c.wish) > 1e-4f;
    float desired = !moving ? 0.f : c.sneak ? SneakSpeed : c.sprint ? SprintSpeed : TrotSpeed;
    if (body.state == QuadrupedBody::Rising) desired = 0;
    if (moving) {
        const float want = glm::degrees(atan2f(c.wish.z, c.wish.x));
        const float maxTurn = glm::mix(260.f, 120.f, glm::clamp(speed / 9.f, 0.f, 1.f)) * dt;
        const float error = remainderf(want - heading, 360.f);
        heading = remainderf(heading + glm::clamp(error, -maxTurn, maxTurn), 360.f);
        desired *= glm::clamp(1.f - fabsf(error) / 120.f, .25f, 1.f);
    }
    speed = approach(speed, desired, (desired > speed ? 6.f : 10.f) * dt);
    const float yaw = glm::radians(heading);
    const glm::vec3 step = glm::vec3(cosf(yaw), 0, sinf(yaw)) * speed * dt;
    velocity = glm::vec3(0);
    if (speed <= 0) return;
    for (glm::vec3 move : {step, glm::vec3(step.x, 0, 0), glm::vec3(0, 0, step.z)}) {
        glm::vec3 next = root + move;
        if (!moveTo(root, next)) continue;
        velocity = glm::vec3(next.x - root.x, 0, next.z - root.z) / dt;
        root = next;
        speed = fminf(speed, glm::length(velocity) + .5f);    // held back by an obstacle: slow down
        return;
    }
    speed = 0;
}

// Procedural leap along a fixed line: gather, flight, landing.
void PlayerWolf::leap(float dt) {
    jumpTime += dt / jumpDuration;
    if (jumpTime >= 1.f) { jumping = false; return; }
    const float t = glm::clamp((jumpTime - .18f) / .68f, 0.f, 1.f);
    glm::vec3 next = glm::mix(jumpStart, jumpEnd, t * t * (3.f - 2.f * t));
    if (!moveTo(root, next)) { jumping = false; speed = 0; return; }
    velocity = glm::vec3(next.x - root.x, 0, next.z - root.z) / dt;
    speed = glm::length(velocity);
    root = next;
}

// Unplanned momentum: one quick step toward the body's capture point.
glm::vec3 PlayerWolf::recover(float dt, float lastSpeed) {
    const glm::vec2 offset = body.captureOffset();
    const float load = glm::length(glm::vec2(speed * glm::radians(yawRate), (speed - lastSpeed) / dt));
    strain = fmaxf(load, strain - dt * 25.f);
    const float trigger = fminf((body.strength < .95f ? .15f : .25f) + .04f * speed, .35f) + fminf(.03f * strain, .4f);
    if (body.state == QuadrupedBody::Standing && !jumping && stepTime <= 0 && glm::length(offset) > trigger) {
        const glm::vec2 m = offset * fminf(1.f, .5f / glm::length(offset));
        glm::vec3 to = root + glm::vec3(m.x, 0, m.y);
        if (moveTo(root, to)) { stepTarget = to; stepTime = .35f; }
    }
    if (stepTime <= 0) return glm::vec3(0);
    stepTime -= dt;
    glm::vec3 d = stepTarget - root;
    d.y = 0;
    const float reach = glm::length(d), most = 2.5f * dt;
    glm::vec3 to = root + (reach > most ? d * (most / reach) : d);
    if (!moveTo(root, to)) { stepTime = 0; return glm::vec3(0); }
    const glm::vec3 move(to.x - root.x, 0, to.z - root.z);
    root = to;
    return move / dt;
}

void PlayerWolf::tick(float dt, const WolfControl& c) {
    // A fallen wolf lies until it rises; the gait restarts where the body is.
    if (body.state == QuadrupedBody::Rising && lastState == QuadrupedBody::Fallen) {
        root = onGround(body.centre());
        heading = body.heading();
        speed = 0;
        gait.reset(wolfSpecies(), root, heading, ground, trunk);
    }
    lastState = body.state;
    if (body.state == QuadrupedBody::Fallen || body.state == QuadrupedBody::Dead) {
        speed = 0;
        jumping = false;
        body.step(dt, gait);
        return;
    }

    const float before = heading, lastSpeed = speed;
    if (c.jump && !jumpHeld && !jumping && speed > 1.f && body.state == QuadrupedBody::Standing) {
        const float yaw = glm::radians(heading), reach = glm::clamp(speed * .55f, 1.5f, 4.5f);
        jumping = true;
        jumpTime = 0;
        jumpStart = root;
        jumpEnd = onGround(root + glm::vec3(cosf(yaw), 0, sinf(yaw)) * reach);
        jumpDuration = .52f + .05f * reach;
        jumpHeight = glm::clamp(.32f + .10f * reach, .40f, .78f);
    }
    jumpHeld = c.jump;
    if (jumping) leap(dt);
    else travel(dt, c);
    yawRate = remainderf(heading - before, 360.f) / dt;
    const glm::vec3 stepVelocity = recover(dt, lastSpeed);

    crouch = approach(crouch, c.sneak && !jumping ? 1.f : 0.f, dt * 2.f);
    jaw = approach(jaw, jumping ? 1.f : speed > 4.f ? .3f : 0.f, dt * 6.f);
    ears = approach(ears, c.sneak ? 1.f : .4f, dt * 4.f);

    GaitInput in;
    in.root = root;
    in.velocity = velocity;
    in.shift = stepVelocity;
    in.urgency = stepTime > 0 ? 1.f : 0.f;
    in.heading = heading;
    in.yawRate = yawRate;
    in.crouch = crouch;
    in.jump = jumping ? jumpTime : 0.f;
    in.jumpHeight = jumpHeight;
    const float yawNow = glm::radians(heading);    // the head follows the camera: ahead only, not at a run
    in.hasGaze = speed < 4.f && !jumping && c.look.x * cosf(yawNow) + c.look.z * sinf(yawNow) > .2f;
    in.gaze = body.p[QuadrupedGait::Head] + c.look * 6.f;
    gait.update(dt, in);
    body.step(dt, gait, in.velocity + in.shift);

    const glm::vec3 held = root;
    body.leash(root, gait, .8f);    // shoved: the plan follows the body
    if (!moveTo(held, root)) root = held;
}
