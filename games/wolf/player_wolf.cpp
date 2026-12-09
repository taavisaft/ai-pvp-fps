#include "player_wolf.h"
#include "animal_path.h"
#include "map.h"
#include "terrain.h"
#include "tree_scatter.h"
#include "prop_scatter.h"
#include "wolf_render.h"
#include <cmath>

namespace {
constexpr float Footprint = .35f;
constexpr float SneakSpeed = .65f, TrotSpeed = 3.0f, SprintSpeed = 11.5f;
constexpr float Gravity = 9.81f;

float ground(float x, float z) { return terrainHeight(x, z); }

// Surface height including steppable low boxes/rocks (up to 0.55 m above refY).
float surfaceHeight(float x, float z, float refY) {
    float y = terrainHeight(x, z);
    for (int i = 0; i < gMapBoxCount; ++i) {
        if (i >= gNatureFenceFirst && i < gNatureFenceFirst + gNatureFenceCount) continue;
        const Box& b = gMapBoxes[i];
        if (fabsf(x - b.center.x) > b.half.x || fabsf(z - b.center.z) > b.half.z) continue;
        const float top = b.center.y + b.half.y;
        if (top > y && top <= refY + .55f) y = top;
    }
    return y;
}

bool trunk(float x, float z) {
    bool hit = false;
    gTreeColGrid.forEachNear(x, z, .1f + gTreeTrunkMaxRadius, [&](int i) {
        const TreeCol& t = gTreeCols[i];
        float dx = t.x - x, dz = t.z - z, r = t.r + .06f;
        hit |= dx * dx + dz * dz < r * r;
    });
    gPropColGrid.forEachNear(x, z, .1f + gPropMaxRadius, [&](int i) {
        const PropInstance& p = gProps[i];
        if (p.height < .6f) return;   // low stones are stepped over
        float dx = p.x - x, dz = p.z - z, r = p.radius * .8f + .06f;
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
    gPropColGrid.forEachNear(p.x, p.z, radius + gPropMaxRadius, [&](int i) {
        const PropInstance& o = gProps[i];
        if (o.height < .6f) return;
        glm::vec2 d(p.x - o.x, p.z - o.z);
        float r = o.radius * .8f + radius, d2 = glm::dot(d, d);
        if (d2 >= r * r || d2 < 1e-8f) return;
        d *= r / sqrtf(d2);
        p.x = o.x + d.x;
        p.z = o.z + d.y;
    });
}

glm::vec3 onGround(glm::vec3 p) { return {p.x, terrainHeight(p.x, p.z), p.z}; }

// Out of map boxes taller than a steppable rock, along the axis of least overlap.
void boxPush(glm::vec3& p) {
    const float y = terrainHeight(p.x, p.z);
    for (int i = 0; i < gMapBoxCount; ++i) {
        if (i >= gNatureFenceFirst && i < gNatureFenceFirst + gNatureFenceCount) continue;
        const Box& b = gMapBoxes[i];
        if (b.center.y + b.half.y < y + .45f || b.center.y - b.half.y > y + .9f) continue;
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

bool moveTo(glm::vec3 from, glm::vec3& to) {
    boxPush(to);
    trunkPush(to, Footprint);
    to = onGround(to);
    // Wade to chest depth: river shoals are fords, the lake is a barrier.
    if (to.y < SEA_LEVEL - .75f && to.y < from.y) return false;
    return animalClearPath(from, to, Footprint, false);
}

float approach(float v, float to, float rate) { return v + glm::clamp(to - v, -rate, rate); }
float wrap01(float v) { return v - floorf(v); }
}

void PlayerWolf::reset(glm::vec3 at, float headingDegrees) {
    const bool hadClips = clips.loaded();
    WolfClipBank savedClips = hadClips ? std::move(clips) : WolfClipBank{};
    *this = PlayerWolf{};
    clips = hadClips ? std::move(savedClips) : WolfClipBank{};
    if (!clips.loaded()) clips.load();

    root = onGround(at);
    heading = headingDegrees;
    fallback.reset(wolfSpecies(), root, heading, ground, trunk);

    if (clips.loaded()) {
        clips.sample(WolfClipBank::Stand, 0.f, true, false, lastLocal.data());
        adaptWolfToTerrain(ik, 0.f, lastLocal.data(), root, glm::radians(heading), 0.f, false,
                           worldPose.data(), surfaceHeight);
    } else {
        worldPose = fallback.joints;
    }
}

glm::vec3 PlayerWolf::focus() const {
    return (worldPose[QuadrupedGait::Pelvis] + worldPose[QuadrupedGait::Chest]) * .5f;
}

const char* PlayerWolf::gaitName() const { return currentGait; }

void PlayerWolf::draw(Renderer& r) const { drawWolfBody(r, worldPose.data(), jaw, ears); }

void PlayerWolf::travel(float dt, const WolfControl& c) {
    const bool moving = glm::dot(c.wish, c.wish) > 1e-4f;
    float desired = !moving ? 0.f : c.sneak ? SneakSpeed : c.sprint ? SprintSpeed : TrotSpeed;
    if (moving) {
        const float want = glm::degrees(atan2f(c.wish.z, c.wish.x));
        const float maxTurn = glm::mix(210.f, 105.f, glm::clamp(speed / 9.f, 0.f, 1.f)) * dt;
        const float error = remainderf(want - heading, 360.f);
        heading = remainderf(heading + glm::clamp(error, -maxTurn, maxTurn), 360.f);
        desired *= glm::clamp(1.f - fabsf(error) / 130.f, .25f, 1.f);
    }
    const float accelRate = desired > speed ? glm::mix(4.5f, 7.5f, glm::clamp(speed / 5.f, 0.f, 1.f)) : 8.5f;
    speed = approach(speed, desired, accelRate * dt);

    const float yaw = glm::radians(heading);
    const glm::vec3 step = glm::vec3(cosf(yaw), 0, sinf(yaw)) * speed * dt;
    velocity = glm::vec3(0);
    if (speed <= 1e-4f) return;
    for (glm::vec3 move : {step, glm::vec3(step.x, 0, 0), glm::vec3(0, 0, step.z)}) {
        glm::vec3 next = root + move;
        if (!moveTo(root, next)) continue;
        velocity = glm::vec3(next.x - root.x, 0, next.z - root.z) / dt;
        root = next;
        speed = fminf(speed, glm::length(velocity) + .5f);
        return;
    }
    speed = 0;
}

void PlayerWolf::leap(float dt) {
    jumpTime += dt / jumpDuration;
    if (jumpTime >= 1.f) {
        jumpTime = 1.f;
        airY = 0.f;
        jumping = false;
        return;
    }
    const float yaw = glm::radians(heading);
    const glm::vec3 step = glm::vec3(cosf(yaw), 0, sinf(yaw)) * speed * dt;
    for (glm::vec3 move : {step, glm::vec3(step.x, 0, 0), glm::vec3(0, 0, step.z)}) {
        glm::vec3 next = root + move;
        if (!moveTo(root, next)) continue;
        velocity = glm::vec3(next.x - root.x, 0, next.z - root.z) / dt;
        root = next;
        break;
    }
    // Flight window in Attack_Run_01_AttackF is t in [0.14, 0.72]; smooth terrain delta
    // over the arc so jumping across slopes lands cleanly, then finish the full landing clip.
    if (jumpTime > .14f && jumpTime < .72f) {
        const float u = (jumpTime - .14f) / .58f;
        const float arc = sinf(u * 3.14159265f);
        const float speedLift = glm::clamp((speed - 5.f) * .04f, 0.f, .25f) * arc;
        airY = (jumpStartY - root.y) * (1.f - u) + speedLift;
    } else {
        airY = 0.f;
    }
}

void PlayerWolf::triggerInertialize(const glm::vec3* fromPose, const glm::vec3* toPose) {
    for (int i = 0; i < WolfClipBank::Joints; ++i)
        inertOff[i] += fromPose[i] - toPose[i];
}

void PlayerWolf::samplePose(float dt, const WolfControl& c, glm::vec3* out) {
    using Id = WolfClipBank::Id;
    glm::vec3 a[WolfClipBank::Joints], b[WolfClipBank::Joints];
    standPhase = wrap01(standPhase + dt / clips.duration(Id::Stand));

    if (jumping) {
        clips.sample(Id::Jump, jumpTime, false, false, out);
        // Strip baked horizontal root surge/stall from the clip so `root` carries smooth momentum.
        const float midX = .5f * (out[QuadrupedGait::Pelvis].x + out[QuadrupedGait::Chest].x);
        for (int i = 0; i < WolfClipBank::Joints; ++i) out[i].x -= midX;
        currentGait = "leap";
        return;
    }

    if (crouch > .5f) {
        const float refSpeed = fmaxf(clips.get(Id::Sneak).speed, .2f);
        const float rate = glm::clamp(speed / refSpeed, .4f, 2.2f);
        phase = wrap01(phase + dt * rate / clips.duration(Id::Sneak));
        const float w = glm::clamp(speed / .25f, 0.f, 1.f);
        clips.sample(Id::Stand, standPhase, true, false, a);
        clips.sample(Id::Sneak, phase, true, true, b);
        for (int i = 0; i < WolfClipBank::Joints; ++i) out[i] = glm::mix(a[i], b[i], w);
        currentGait = w > .15f ? "sneak" : "stand";
        return;
    }

    // 1D phase-synced speed ladder: WalkSlow -> Walk -> Trot -> Run -> Sprint.
    static constexpr Id Ladder[5] = {Id::WalkSlow, Id::Walk, Id::Trot, Id::Run, Id::Sprint};
    static constexpr const char* Names[5] = {"walk", "walk", "trot", "run", "sprint"};
    float speeds[5]{};
    for (int i = 0; i < 5; ++i) speeds[i] = clips.get(Ladder[i]).speed;

    const float turnPace = fabsf(glm::radians(yawRate)) * .32f;
    const float effSpeed = fmaxf(speed, turnPace);
    if (effSpeed < .06f) {
        clips.sample(Id::Stand, standPhase, true, false, out);
        currentGait = "stand";
        return;
    }

    if (effSpeed <= speeds[0]) {
        const float w = glm::clamp(effSpeed / speeds[0], 0.f, 1.f);
        const float rate = glm::clamp(effSpeed / speeds[0], .55f, 1.2f);
        phase = wrap01(phase + dt * rate / clips.duration(Ladder[0]));
        clips.sample(Id::Stand, standPhase, true, false, a);
        clips.sample(Ladder[0], phase, true, true, b);
        for (int i = 0; i < WolfClipBank::Joints; ++i) out[i] = glm::mix(a[i], b[i], w * w * (3.f - 2.f * w));
        currentGait = w > .2f ? "walk" : "stand";
        return;
    }

    int lo = 0;
    while (lo < 3 && effSpeed > speeds[lo + 1]) ++lo;
    const int hi = lo + 1;
    const float t = glm::clamp((effSpeed - speeds[lo]) / fmaxf(speeds[hi] - speeds[lo], .01f), 0.f, 1.f);
    const float blendSpeed = glm::mix(speeds[lo], speeds[hi], t);
    const float blendDur = glm::mix(clips.duration(Ladder[lo]), clips.duration(Ladder[hi]), t);
    const float rate = glm::clamp(effSpeed / fmaxf(blendSpeed, .1f), .65f, 1.35f);
    phase = wrap01(phase + dt * rate / blendDur);

    clips.sample(Ladder[lo], phase, true, true, a);
    clips.sample(Ladder[hi], phase, true, true, b);
    for (int i = 0; i < WolfClipBank::Joints; ++i) out[i] = glm::mix(a[i], b[i], t);
    currentGait = t < .5f ? Names[lo] : Names[hi];
    (void)c;
}

void PlayerWolf::tick(float dt, const WolfControl& c) {
    const float before = heading;
    if (c.jump && !jumpHeld && !jumping && speed > .8f) {
        jumping = true;
        jumpTime = 0.f;
        airY = 0.f;
        jumpStartY = root.y;
        jumpDuration = clips.loaded() ? clips.duration(WolfClipBank::Jump) : .95f;
        speed = fmaxf(speed, 4.5f);    // carry forward momentum through the full leap
    }
    jumpHeld = c.jump;

    if (jumping) leap(dt);
    else travel(dt, c);
    yawRate = dt > 0 ? remainderf(heading - before, 360.f) / dt : 0.f;

    crouch = approach(crouch, c.sneak && !jumping ? 1.f : 0.f, dt * 3.f);
    jaw = approach(jaw, jumping ? 1.f : speed > 5.f ? .35f : 0.f, dt * 6.f);
    ears = approach(ears, c.sneak ? 1.f : .4f, dt * 4.f);

    if (!clips.loaded()) {
        GaitInput in;
        in.root = root;
        in.velocity = velocity;
        in.heading = heading;
        in.yawRate = yawRate;
        in.crouch = crouch;
        in.jump = jumping ? jumpTime : 0.f;
        in.jumpHeight = .55f;
        fallback.update(dt, in);
        worldPose = fallback.joints;
        currentGait = wolfSpecies().gaits[fallback.gait].name;
        return;
    }

    // Sample clip pose and inertialize across discrete mode switches (normal / sneak / jump).
    glm::vec3 local[WolfClipBank::Joints];
    samplePose(dt, c, local);
    const int mode = jumping ? 2 : crouch > .5f ? 1 : 0;
    if (mode != lastMode) {
        triggerInertialize(lastLocal.data(), local);
        lastMode = mode;
    }

    // Critically damped spring decay on inertialization offsets (half-life ~0.07 s).
    const float omega = 18.f;
    const float decay = expf(-omega * dt);
    for (int i = 0; i < WolfClipBank::Joints; ++i) {
        const glm::vec3 x0 = inertOff[i];
        const glm::vec3 v0 = inertVel[i];
        const glm::vec3 c1 = v0 + x0 * omega;
        inertOff[i] = (x0 + c1 * dt) * decay;
        inertVel[i] = (v0 - c1 * (omega * dt)) * decay;
        local[i] += inertOff[i];
        lastLocal[i] = local[i];
    }

    // Smooth additive steering (spine bend, banking lean, head look-at).
    const float follow = 1.f - expf(-dt * 8.f);
    const float yawRadRate = glm::radians(yawRate);
    const float wantBend = glm::clamp(yawRadRate * .14f, -.32f, .32f);
    const float wantLean = glm::clamp(yawRadRate * .055f * glm::clamp(speed / 3.f, 0.f, 1.f), -.32f, .32f);
    bend += (wantBend - bend) * follow;
    lean += (wantLean - lean) * follow;

    const float yawNow = glm::radians(heading);
    const glm::vec3 fwd(cosf(yawNow), 0, sinf(yawNow)), right(-fwd.z, 0, fwd.x);
    float wantLookYaw = glm::clamp(yawRadRate * .25f, -.55f, .55f), wantLookPitch = 0.f;
    if (!jumping && speed < 6.f && glm::dot(c.look, fwd) > .25f) {
        wantLookYaw = glm::clamp(atan2f(glm::dot(c.look, right), glm::dot(c.look, fwd)), -.75f, .75f);
        wantLookPitch = glm::clamp(asinf(glm::clamp(c.look.y, -.6f, .6f)), -.45f, .45f);
    }
    lookYaw += (wantLookYaw - lookYaw) * follow;
    lookPitch += (wantLookPitch - lookPitch) * follow;

    applyWolfSteering(local, bend, lean, lookYaw, lookPitch);
    adaptWolfToTerrain(ik, dt, local, root, yawNow, airY, jumping, worldPose.data(), surfaceHeight);
}
