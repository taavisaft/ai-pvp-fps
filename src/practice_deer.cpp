#include "practice_deer.h"
#include "terrain.h"
#include <cmath>

const PracticeDeer::Bone PracticeDeer::bones[BoneCount] = {
    {Pelvis, Chest, {.16f, .16f}}, {Chest, NeckBase, {.076f, .091f}},
    {NeckBase, Poll, {.055f, .062f}}, {Poll, Muzzle, {.056f, .064f}},
    {Chest, FrontLeft, {.079f, .085f}}, {Chest, FrontRight, {.079f, .085f}},
    {Pelvis, HindLeft, {.084f, .091f}}, {Pelvis, HindRight, {.084f, .091f}},
    {FrontLeft, FrontLeft+1, {.048f, .053f}}, {FrontLeft+1, FrontLeft+2, {.026f, .031f}},
    {FrontLeft+2, FrontLeft+3, {.022f, .026f}},
    {FrontRight, FrontRight+1, {.048f, .053f}}, {FrontRight+1, FrontRight+2, {.026f, .031f}},
    {FrontRight+2, FrontRight+3, {.022f, .026f}},
    {HindLeft, HindLeft+1, {.057f, .062f}}, {HindLeft+1, HindLeft+2, {.030f, .035f}},
    {HindLeft+2, HindLeft+3, {.022f, .026f}},
    {HindRight, HindRight+1, {.057f, .062f}}, {HindRight+1, HindRight+2, {.030f, .035f}},
    {HindRight+2, HindRight+3, {.022f, .026f}},
    {FrontLeft, FrontRight, {.072f, .079f}}, {HindLeft, HindRight, {.078f, .083f}},
    {FrontLeft, HindLeft, {.055f, .088f}}, {FrontRight, HindRight, {.055f, .088f}}
};

namespace {
constexpr float HoofHeight = .034f;
constexpr float JumpSpeed = 3.25f;

glm::vec3 onGround(glm::vec3 pos) {
    pos.y = terrainHeight(pos.x, pos.z);
    return pos;
}

glm::vec3 hoofAt(glm::vec3 position) {
    return onGround(position) + glm::vec3(0, HoofHeight, 0);
}

// Fixed femur/humerus length, then a two-link IK solve for hock/carpus and hoof.
void leg(glm::vec3* joints, glm::vec3 target, glm::vec3 forward, bool hind) {
    const float thigh = hind ? .265f : .22f;
    const float shin = hind ? .295f : .28f;
    const float cannon = hind ? .285f : .31f;
    const float bend = hind ? 1.f : -1.f;
    glm::vec3 direction = glm::normalize(target - joints[0]);
    joints[1] = joints[0] + thigh * glm::normalize(direction + forward * (bend * .48f));
    glm::vec3 delta = target - joints[1];
    float distance = glm::length(delta);
    glm::vec3 axis = distance > .0001f ? delta / distance : glm::vec3(0, -1, 0);
    float reach = glm::clamp(distance, fabsf(shin - cannon) + .001f, shin + cannon - .001f);
    glm::vec3 pole = forward - axis * glm::dot(axis, forward);
    if (glm::dot(pole, pole) < .0001f) pole = glm::vec3(0, 1, 0) - axis * axis.y;
    pole = glm::normalize(pole) * -bend;
    float along = (shin * shin - cannon * cannon + reach * reach) / (2.f * reach);
    float lift = sqrtf(fmaxf(0, shin * shin - along * along));
    joints[2] = joints[1] + axis * along + pole * lift;
    joints[3] = joints[1] + axis * reach;
}
}

void PracticeDeer::reset(const glm::vec3& spawn) {
    resetAt(spawn + glm::vec3(-2.8f, 0, 8.5f), 180.f);
}

void PracticeDeer::resetAt(glm::vec3 position, float yaw) {
    *this = PracticeDeer{};
    root = onGround(position);
    heading = yaw;
    pose(0, 0);
    previous = joints;
}

void PracticeDeer::tick(float dt, const Player& player) {
    if (dead) {
        deadTime += dt;
        if (deadTime >= 12.f) resetAt(root, heading);
        else if (!settled) stepCorpse(dt);
        return;
    }

    previous = joints;
    clock += dt;
    if (clock >= 120.f) clock -= 120.f;
    const glm::vec3 start = root;
    follow(dt, player);
    const float gaitSpeed = glm::length(glm::vec2(root.x - start.x, root.z - start.z)) / dt;
    stride += gaitSpeed * dt / glm::mix(.95f, 2.05f, lobbySmooth(1, 8.f, gaitSpeed));
    stride -= floorf(stride);
    graze = glm::mix(graze, !following && !retreating ? 1.f : 0.f, fminf(1, dt * 3.f));

    const bool rising = player.velY > 1.f;
    if (following && !playerRising && rising && !airborne && gaitSpeed > 2.f) {
        airborne = true;
        elevation = start.y;
        verticalSpeed = JumpSpeed;
    }
    playerRising = rising;
    if (airborne) {
        elevation += verticalSpeed * dt;
        verticalSpeed -= GRAVITY * dt;
    }
    pose(dt, gaitSpeed);
}

void PracticeDeer::pose(float dt, float speed) {
    root = onGround(root);
    float jumpClearance = elevation - root.y;
    if (airborne && jumpClearance <= 0.f && verticalSpeed < 0.f) airborne = false;
    float tuck = airborne ? lobbySmooth(.02f, .36f, jumpClearance) : 0.f;
    const float yaw = glm::radians(heading);
    glm::vec3 forward(cosf(yaw), 0, sinf(yaw));
    glm::vec3 right = glm::cross(glm::vec3(0, 1, 0), forward);
    float run = lobbySmooth(1.1f, 3.7f, speed);
    float moving = lobbySmooth(0.f, .8f, speed);
    float bob = moving * glm::mix(.012f, .045f, run) * cosf(stride * 12.566371f);
    const float terrainPitch = atan2f(onGround(root + forward * .36f).y
                                   - onGround(root - forward * .36f).y, .72f);
    const float terrainRoll = atan2f(onGround(root + right * .23f).y
                                  - onGround(root - right * .23f).y, .46f);
    float pitch = terrainPitch * (1.f - tuck) +
                  .32f * tuck * glm::clamp(verticalSpeed / JumpSpeed, -1.f, 1.f) - .15f * graze;
    if (airborne) root.y = elevation;
    glm::vec3 up(0, 1, 0);
    glm::vec3 shoulderAxis = cosf(terrainRoll) * right + sinf(terrainRoll) * up;
    glm::vec3 spine = cosf(pitch) * forward + sinf(pitch) * up;
    glm::vec3 body = root + up * (.76f + bob);
    joints[Pelvis] = body - spine * .37f;
    joints[Chest] = body + spine * .33f;
    float neckAngle = terrainPitch * graze + glm::radians(glm::mix(56.f, -52.f, graze) - 9.f * run);
    float baseAngle = glm::mix(neckAngle, glm::radians(-14.f), .20f);
    joints[NeckBase] = joints[Chest] + .29f * (forward * cosf(baseAngle) + up * sinf(baseAngle));
    joints[Poll] = joints[NeckBase] + .36f * (forward * cosf(neckAngle) + up * sinf(neckAngle));
    float headAngle = terrainPitch * graze + glm::radians(glm::mix(-17.f, -62.f + 4.f * sinf(clock * 15.f), graze));
    joints[Muzzle] = joints[Poll] + .24f * (forward * cosf(headAngle) + up * sinf(headAngle));

    constexpr int hips[] = {FrontLeft, FrontRight, HindLeft, HindRight};
    constexpr float walkPhase[] = {0, .5f, .25f, .75f};
    constexpr float runPhase[] = {0, .20f, .57f, .75f};
    for (int i = 0; i < 4; ++i) {
        bool hind = i >= 2;
        float side = i % 2 ? .12f : -.12f;
        float along = hind ? -.37f : .33f;
        joints[hips[i]] = (hind ? joints[Pelvis] : joints[Chest]) + shoulderAxis * side - up * .025f;
        Foot& foot = feet[i];
        float phase = stride + glm::mix(walkPhase[i], runPhase[i], run);
        phase -= floorf(phase);
        float duty = glm::mix(.67f, .43f, run);
        glm::vec3 neutral = hoofAt(root + right * side + forward * along);
        glm::vec3 target = neutral;
        if (airborne) {
            target += up * (jumpClearance + tuck * (hind ? .27f : .23f));
            target += forward * (tuck * (hind ? -.20f : .13f));
            foot = {neutral, neutral, true};
        } else if (moving < .04f || dt == 0) {
            foot.planted = true;
            foot.goal = foot.start = glm::mix(foot.goal, neutral, dt == 0 ? 1.f : fminf(1, dt * 8));
            target = foot.goal;
        } else if (phase < duty) {
            foot.planted = true;
            target = foot.goal;
        } else {
            if (foot.planted) {
                foot.start = foot.goal;
                float step = glm::mix(.95f, 2.05f, lobbySmooth(1, 8.f, speed));
                float advance = step * (1.f - phase + duty * .5f);
                foot.goal = hoofAt(neutral + forward * advance);
                foot.planted = false;
            }
            float swing = (phase - duty) / (1.f - duty);
            target = glm::mix(foot.start, foot.goal, lobbySmooth(0, 1, swing));
            target.y = fmaxf(target.y, neutral.y) + glm::mix(.095f, .22f, run) * sinf(swing * 3.14159265f);
        }
        leg(joints.data() + hips[i], target, forward, hind);
    }
}

HitRegion PracticeDeer::region(const Bone& bone) const {
    glm::vec3 delta = joints[bone.b] - joints[bone.a];
    float length = glm::length(delta);
    glm::vec3 y = length > .0001f ? delta / length : glm::vec3(0, 1, 0);
    glm::vec3 up = fabsf(y.y) > .98f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    glm::vec3 x = glm::normalize(glm::cross(up, y));
    glm::vec3 z = glm::cross(x, y);
    glm::vec3 center = (joints[bone.a] + joints[bone.b]) * .5f;
    const glm::mat4 frame(glm::vec4(x, 0), glm::vec4(y, 0), glm::vec4(z, 0), glm::vec4(center, 1));
    return {frame, glm::inverse(frame), {bone.half.x, length * .5f, bone.half.y}, 1.f};
}

PracticeBulletTarget PracticeDeer::bulletTarget() {
    return {this,
        [](const void* context, const glm::vec3& a, const glm::vec3& b, float& closest) {
            const auto& deer = *static_cast<const PracticeDeer*>(context);
            float broad;
            if (deer.dead || !segmentAabb(a, b, deer.root + glm::vec3(0, .65f, 0),
                                          {1.6f, .85f, 1.6f}, broad) || broad >= closest)
                return -1;
            int hit = -1;
            for (int i = 0; i < BoneCount; ++i) {
                float fraction;
                if (segmentHitRegion(a, b, deer.region(bones[i]), fraction) && fraction < closest) {
                    closest = fraction;
                    hit = i;
                }
            }
            return hit;
        },
        [](void* context, int bone, const glm::vec3& direction) {
            static_cast<PracticeDeer*>(context)->collapse(bone, direction);
        }};
}
