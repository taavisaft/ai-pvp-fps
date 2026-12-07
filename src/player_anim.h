#pragma once
#include <glm/glm.hpp>
#include <cmath>
#include "game.h"
#include "foot_plant.h"

inline float wrapAngleDeg(float a) {
    while (a > 180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    return a;
}

// Client-only cosmetic animation inputs. The server poses with none of this, so
// hit regions stay the authoritative rest-stride pose.
struct PoseAnim {
    glm::vec3 feet[2]{};
    glm::vec3 footForward[2]{{0,0,1},{0,0,1}};
    bool planted=false,unarmed=false,hasBodyYaw=false;
    float bodyYaw = 90.0f;  // decoupled lower-body facing (degrees)
    glm::vec3 move{0.0f};   // world-space direction of travel
    float phase   = 0.0f;   // gait cycle, radians
    float amp     = 0.0f;   // 0 still .. 1 walking
    float run     = 0.0f;   // 0 walk .. 1 fast run
    float sprint  = 0.0f;   // 0 normal .. 1 forward sprint (Shift+W only)
    float fwdFrac = 0.0f;   // -1 backpedal .. 0 strafe .. +1 forward
    float latFrac = 0.0f;   // 0 forward/back .. 1 pure lateral strafe
    float leanFwd = 0.0f;   // dynamic forward/back acceleration lean (-1..1)
    float leanSide= 0.0f;   // dynamic lateral strafe/turn banking (-1..1)
    float yawRate = 0.0f;   // smoothed turn rate (deg/s) for weapon/body lag
    float idleT   = 0.0f;   // seconds standing, drives breathing and weight shift
    float airT    = -1.0f;  // seconds since takeoff, <0 on the ground
    float landT   = -1.0f;  // seconds since landing, <0 once recovered
    float velY    = 0.0f;
    float recoil  = 0.0f;   // 1 on fire, decays; pulls the gun back
    float flash   = 0.0f;   // >0 draws the muzzle flash
};

constexpr float WALK_CYCLE_M = 1.32f;
constexpr float RUN_CYCLE_M  = 2.60f;
constexpr float LAND_RECOVER_S = 0.28f;

struct PlayerAnimState {
    FootPlants plants;
    PoseAnim  pose;
    float     speed     = 0.0f;
    float     prevYaw   = 90.0f;
    glm::vec3 prevPos{0.0f};
    glm::vec3 smoothVel{0.0f};
    bool      prevValid = false;
    bool      prevAir   = false;

    void reset() { *this = PlayerAnimState{}; }

    void update(const glm::vec3& pos, bool airborne, float velY, float dt,float crouch=0,float yaw=90) {
        float step = dt > 1e-4f ? dt : 1e-4f;
        float sp = 0.0f;
        glm::vec3 velocity(0);
        if (prevValid) {
            glm::vec3 d = pos - prevPos; d.y = 0.0f;
            sp = glm::length(d) / step;
            velocity=d/step;
            if(glm::length(d)>.0001f) pose.move=glm::normalize(d);
            float yr = wrapAngleDeg(yaw - prevYaw) / step;
            pose.yawRate += (glm::clamp(yr, -360.0f, 360.0f) - pose.yawRate) * fminf(1.0f, dt * 10.0f);
        } else {
            pose.bodyYaw = yaw;
            pose.hasBodyYaw = true;
            pose.yawRate = 0.0f;
        }
        prevPos = pos; prevYaw = yaw; prevValid = true;
        // Dynamic acceleration lean projected onto camera forward/right.
        glm::vec3 acc = (velocity - smoothVel) / step;
        smoothVel += (velocity - smoothVel) * fminf(1.0f, dt * 8.0f);
        float yrRad = glm::radians(yaw);
        glm::vec3 fwd(cosf(yrRad), 0.0f, sinf(yrRad));
        glm::vec3 rgt(-sinf(yrRad), 0.0f, cosf(yrRad));
        float targetLeanFwd  = glm::clamp(glm::dot(acc, fwd) / 14.0f, -1.0f, 1.0f);
        float targetLeanSide = glm::clamp(glm::dot(acc, rgt) / 14.0f, -1.0f, 1.0f);
        pose.leanFwd  += (targetLeanFwd  - pose.leanFwd)  * fminf(1.0f, dt * 8.0f);
        pose.leanSide += (targetLeanSide - pose.leanSide) * fminf(1.0f, dt * 8.0f);

        // Decoupled lower-body yaw: aligns toward forward/diagonal travel; stays
        // squared toward the threat while strafing; turns in place past 45 deg when idle.
        float targetBodyYaw = pose.bodyYaw;
        if (sp > 0.15f) {
            float moveYaw = glm::degrees(atan2f(velocity.z, velocity.x));
            float diff = wrapAngleDeg(moveYaw - yaw);
            if (fabsf(diff) < 60.0f)       targetBodyYaw = yaw + diff * 0.45f;
            else if (fabsf(diff) > 120.0f) targetBodyYaw = yaw + wrapAngleDeg(diff + 180.0f) * 0.25f;
            else                           targetBodyYaw = yaw + glm::clamp(diff, -12.0f, 12.0f);
            pose.bodyYaw = wrapAngleDeg(pose.bodyYaw + wrapAngleDeg(targetBodyYaw - pose.bodyYaw) * fminf(1.0f, dt * 10.0f));
        } else {
            float aimDiff = wrapAngleDeg(yaw - pose.bodyYaw);
            if (fabsf(aimDiff) > 45.0f)
                pose.bodyYaw = wrapAngleDeg(pose.bodyYaw + aimDiff * fminf(1.0f, dt * 6.0f));
        }

        if(speed<.10f && sp>.15f) {
            pose.phase=1.5707963f;
            for(auto& foot:plants.feet) foot.wasSwing=false;
        }
        speed += (sp - speed) * fminf(1.0f, dt * 18.0f);
        float fwdSpeed = glm::dot(velocity, fwd);
        float latSpeed = fabsf(glm::dot(velocity, rgt));
        float targetFwdFrac = sp > 0.15f ? glm::clamp(fwdSpeed / sp, -1.0f, 1.0f) : 0.0f;
        float targetLatFrac = sp > 0.15f ? glm::clamp(latSpeed / sp, 0.0f, 1.0f) : 0.0f;
        pose.fwdFrac += (targetFwdFrac - pose.fwdFrac) * fminf(1.0f, dt * 10.0f);
        pose.latFrac += (targetLatFrac - pose.latFrac) * fminf(1.0f, dt * 10.0f);

        float walk = fminf(1.0f, speed / .8f);
        float run  = glm::clamp((speed - 2.0f) / 2.5f, 0.0f, 1.0f)*(1-crouch);
        float spr  = glm::clamp((fwdSpeed - 5.4f) / 2.0f, 0.0f, 1.0f)*(1-crouch);
        pose.amp += (walk - pose.amp) * fminf(1.0f, dt * 10.0f);
        pose.run += (run - pose.run) * fminf(1.0f, dt * 6.0f);
        pose.sprint += (spr - pose.sprint) * fminf(1.0f, dt * 8.0f);
        // Short athletic side-step cycle for fast lateral strafing (prevents wide leg splits).
        float fwdCycle = glm::mix(WALK_CYCLE_M, RUN_CYCLE_M, pose.run);
        float fastLat = pose.latFrac * glm::clamp((speed - 1.8f) / 1.5f, 0.0f, 1.0f);
        float cycle = glm::mix(glm::mix(fwdCycle, WALK_CYCLE_M, pose.latFrac), 0.72f, fastLat)
                    * glm::mix(1.0f, .55f, crouch);
        pose.phase += speed * (6.2831853f / cycle) * dt;
        if (pose.phase > 62.831853f) pose.phase -= 62.831853f;
        plants.update(pos,velocity,pose.bodyYaw,pose.phase,cycle,pose.run*(1.0f-pose.latFrac),crouch,step,airborne);
        pose.planted=plants.valid;
        for(int side=0;side<2;++side) {
            pose.feet[side]=plants.feet[side].point;
            pose.footForward[side]=plants.feet[side].forward;
        }
        pose.idleT = pose.amp < 0.05f ? pose.idleT + dt : 0.0f;
        pose.velY = velY;
        if (airborne) {
            pose.airT = pose.airT < 0.0f ? 0.0f : pose.airT + dt;
            pose.landT = -1.0f;
        } else {
            if (prevAir) pose.landT = 0.0f;
            else if (pose.landT >= 0.0f) {
                pose.landT += dt;
                if (pose.landT > LAND_RECOVER_S) pose.landT = -1.0f;
            }
            pose.airT = -1.0f;
        }
        prevAir = airborne;
    }

    glm::vec3 velocity(const glm::vec3& pos, float dt) const {
        if (!prevValid) return glm::vec3(0.0f);
        return (pos - prevPos) / (dt > 1e-4f ? dt : 1e-4f);
    }
};

// Whole-body offsets for one frame of the current clip blend, in the figure's
// local frame (+Z forward, +X left, metres and radians).
struct AnimLayer {
    glm::vec3 pelvis{0.0f};
    float pelvisRoll = 0.0f;
    float torsoPitch = 0.0f, torsoRoll = 0.0f, torsoYaw = 0.0f;
    float headPitch = 0.0f, headYaw = 0.0f;
    glm::vec3 gun{0.0f};
    float stride = 0.38f, lift = 0.16f;
    float legTuck = 0.0f;
};

inline AnimLayer evalAnim(const PoseAnim& a, float crouch) {
    AnimLayer L;
    const float ph = a.phase, amp = a.amp, run = a.run;
    float breathe = sinf(a.idleT * 1.6f);
    float shift   = sinf(a.idleT * 0.45f);
    float idle    = (1.0f - amp) * fminf(1.0f, a.idleT * 2.0f);
    L.pelvis.y   += idle * breathe * 0.008f;
    L.pelvis.x   += idle * shift * 0.028f;
    L.pelvisRoll += idle * shift * 0.025f;
    L.torsoRoll  += idle * shift * 0.040f;
    L.torsoPitch += idle * breathe * 0.015f;
    L.headYaw    += idle * sinf(a.idleT * 0.31f + 1.0f) * 0.09f;
    L.gun.y      += idle * breathe * 0.005f;

    float bob2 = sinf(ph * 2.0f);
    float sway = sinf(ph);
    float spr = a.sprint;
    float fwdLean = amp * (0.04f * fmaxf(0.0f, a.fwdFrac) + 0.18f * spr - 0.03f * fmaxf(0.0f, -a.fwdFrac));
    L.pelvis.y   += amp * (-0.012f - 0.020f * spr) * (0.5f - 0.5f * bob2) - spr * 0.04f;
    L.pelvis.x   += amp * sway * glm::mix(0.014f, 0.006f, a.latFrac) * (1.0f + crouch * 0.5f);
    L.pelvisRoll += amp * sway * glm::mix(0.020f, 0.010f, a.latFrac);
    L.torsoYaw   += amp * sway * glm::mix(0.05f, 0.10f, spr) * (1.0f - 0.65f * a.latFrac);
    L.torsoRoll  += amp * sway * 0.020f * (1.0f - a.latFrac) + a.leanSide * 0.05f
                  + glm::clamp(a.yawRate * 0.00035f, -0.04f, 0.04f);
    L.torsoPitch += fwdLean + crouch * 0.25f + a.leanFwd * 0.06f;
    L.headPitch  -= fwdLean * 0.65f + crouch * 0.12f + a.leanFwd * 0.04f;
    L.gun        += amp * glm::vec3(sway * 0.010f, bob2 * glm::mix(0.012f, 0.030f, spr),
                                    sinf(ph * 2.0f + 0.8f) * spr * 0.025f)
                  + glm::vec3(glm::clamp(-a.yawRate * 0.00015f, -0.025f, 0.025f), 0.0f, 0.0f);
    float cycle=glm::mix(WALK_CYCLE_M,RUN_CYCLE_M,run)*glm::mix(1.0f,.55f,crouch);
    L.stride = cycle*.5f*glm::mix(.54f,.34f,run)*amp;
    L.lift   = glm::mix(glm::mix(.09f,.055f,crouch),.18f,run)*amp;

    if (a.airT >= 0.0f) {
        float t = fminf(1.0f, a.airT * 5.0f);
        float rising = glm::clamp(a.velY / JUMP_SPEED, -1.0f, 1.0f);
        L.legTuck    = t * (0.55f + 0.25f * fmaxf(0.0f, rising));
        L.torsoPitch += t * 0.12f;
        L.gun.y      += t * 0.04f;
        L.pelvis.y   -= t * 0.04f;
    }
    if (a.landT >= 0.0f) {
        float t = a.landT / LAND_RECOVER_S;
        float dip = sinf(t * 3.14159265f);
        L.pelvis.y   -= dip * 0.11f;
        L.torsoPitch += dip * 0.18f;
        L.gun.y      -= dip * 0.03f;
    }
    return L;
}
