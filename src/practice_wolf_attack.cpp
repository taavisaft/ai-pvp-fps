#include "practice_wolf.h"
#include "animal_path.h"
#include "terrain.h"
#include <cmath>
#include <cstdio>

namespace {
using A = ActionProfile;
constexpr float Footprint = .35f;
glm::vec3 onGround(glm::vec3 p) { return {p.x, terrainHeight(p.x, p.z), p.z}; }
float flatDistance(glm::vec3 a, glm::vec3 b) { return glm::length(glm::vec2(a.x - b.x, a.z - b.z)); }
float approach(float v, float to, float rate) { return v + glm::clamp(to - v, -rate, rate); }
}

void PracticeWolf::stateInput(GaitInput& in) const {
    in.fear = fear;
    in.angry = angry;
    in.action = action;
    in.actionTime = actionTime;
    in.actionMirror = actionMirror;
    in.jump = jumping ? jumpTime : 0.f;
    in.jumpHeight = jumpHeight;
    in.strike = striking ? strikeTime : 0.f;
    in.hasAim = ((action >= 0 || jumping) && prey && mode == Lunge) || striking;
    if (striking) in.aim = strikeAim;
    else if (in.hasAim) in.aim = prey->nearestPart(body.p[QuadrupedGait::Muzzle]);
    in.sit = sit;
    in.lie = lie;
    in.sitUp = upright;
    in.lieDirect = lieDown;
    in.restHit = restHit;
    in.restHitTime = restHitTime;
    for (int i = 0; i < 4; ++i) in.hurt[i] = hurt[i];
}

void PracticeWolf::startAction(int kind) {
    jumping = striking = false;
    action = kind;
    actionTime = 0;
    actionStart = root;
    actionHeading = heading;
    actionReach = 1;
    actionMirror = false;
    if (kind >= A::LeapAhead && kind <= A::LeapRight && prey) homeIn(true);
    static const char* names[A::KindCount] = {"angry", "low strike", "high strike", "leap", "leap left", "leap right",
                                              "glance", "scent", "eat", "hit (left)", "hit (right)", "dying", "dying",
                                              "burst start", "burst start", "turn about", "burst start", "burst start",
                                              "stalk start"};
    if (log) printf("[wolf] %s\n", names[kind]);
}

// Leaps home on the prey until near peak reach: heading and travel scale chosen so
// the muzzle arrives a bite short of where the prey will be.
void PracticeWolf::homeIn(bool start) {
    const float peak = .35f;
    const float left = fmaxf(peak - actionTime, 0.f) * wolfSpecies().actions[action].duration;
    const glm::vec3 there = prey->position() + prey->velocity() * left;
    const float want = glm::degrees(atan2f(there.z - actionStart.z, there.x - actionStart.x));
    const float travel = gait.actionChannel(action, A::Forward, peak);
    const float muzzle = gait.actionChannel(action, A::MuzzleF, peak);
    const float reach = glm::clamp((flatDistance(there, actionStart) - muzzle - .45f) / fmaxf(travel, .1f), .5f, 2.5f);
    actionHeading = start ? want : actionHeading + glm::clamp(remainderf(want - actionHeading, 360.f), -2.f, 2.f);
    actionReach = start ? reach : actionReach + (reach - actionReach) * .1f;
}

void PracticeWolf::startJump(glm::vec3 to) {
    action = -1;
    jumping = true;
    jumpTime = 0;
    jumpStart = root;
    jumpEnd = onGround(to);
    const float dist = glm::clamp(flatDistance(jumpStart, jumpEnd), 1.f, 4.5f);
    jumpDuration = .52f + .05f * dist;
    jumpHeight = glm::clamp(.32f + .10f * dist, .40f, .78f);
    if (log) printf("[wolf] dynamic pounce %.1f m\n", dist);
}

// Threat: the angry stance facing the player, guarding a kill or warning them off;
// too close and it strikes, then flees. Attacks move the root along the measured
// travel and turn of their clip; the gait and body do the rest.
void PracticeWolf::attack(float dt, const Player& player) {
    const float toPlayer = flatDistance(player.pos, root);
    if (treadmill <= 0 && (action < 0 || (action >= A::Glance && action <= A::Eat))) {    // idling or eating: can turn to threat
        const bool guarding = mode == Feed && toPlayer < 8.f;
        if (guarding || (mode == Watch && toPlayer < 9.f && random() < dt * .15f)) {
            mode = Threat;
            action = -1;
            timer = 8.f + 6.f * random();
            if (log) printf("[wolf] threat\n");
        }
    }
    if (mode == Threat) {
        const float want = glm::degrees(atan2f(player.pos.z - root.z, player.pos.x - root.x));
        if (action < 0 && !striking) heading = remainderf(heading + glm::clamp(remainderf(want - heading, 360.f), -200.f * dt, 200.f * dt), 360.f);
        if (action < 0 && !striking && toPlayer < 3.f) {
            striking = true;
            strikeTime = 0.f;
            strikeAim = player.pos + glm::vec3(0, player.crouched ? .75f : 1.05f, 0);
            if (log) printf("[wolf] dynamic strike\n");
        }
        if (action < 0 && !striking && (toPlayer > 14.f || timer <= 0)) {
            const bool kill = prey && !prey->alive() && flatDistance(prey->position(), root) < 3.f;
            mode = kill ? Feed : Idle;
            timer = kill ? 10.f : 2.f;
        }
    }
    // Idle: now and then a glance aside or a scent of the air. Feeding: the measured
    // meal loops. Either ends at once when the mode moves on.
    if ((action == A::Eat && mode != Feed) || ((action == A::Glance || action == A::Scent) && mode != Idle)) action = -1;
    if (action < 0 && speed < (mode == Feed ? .3f : .1f) && sit < .01f && body.state == QuadrupedBody::Standing) {
        if (mode == Idle && random() < dt * .25f) startAction(random() < .5f ? A::Glance : A::Scent);
        else if (mode == Feed) startAction(A::Eat);
    }
    // From a standstill into a fast mode: the measured burst start. At speed with the
    // target behind: the measured turn about (mirrored for a left turn).
    const bool fast = mode == Chase || mode == Flee || mode == Run;
    if (fast && action < 0 && !jumping && sit < .01f && body.state == QuadrupedBody::Standing) {
        const float behind = remainderf(glm::degrees(atan2f(target.z - root.z, target.x - root.x)) - heading, 360.f);
        if (speed < .5f) {    // either of the clips' two takes
            const bool other = random() < .5f;
            // (the sprint's other take ends at 15.6 m/s, past the chase's pace: not used)
            startAction(mode == Chase ? A::StartSprint : (other ? A::StartRun2 : A::StartRun));
        }
        else if (speed > 5.f && fabsf(behind) > 140.f) {
            startAction(A::TurnAbout);
            actionMirror = behind < 0;
        }
    }
    if (mode != Stalk) crept = false;
    else if (!crept && action < 0 && speed < .1f && sit < .01f && body.state == QuadrupedBody::Standing) {
        startAction(A::StartSneak);    // the measured first creeping step, once per stalk
        crept = true;
    }
    const bool strikeAct = striking || action == A::StrikeLow || action == A::StrikeHigh;
    angry = approach(angry, mode == Threat || strikeAct ? 1.f : 0.f, dt * 2.f);    // stance in 0.5 s
    actionVelocity = glm::vec3(0);
    if (striking) {
        strikeTime += dt / .72f;
        strikeAim = player.pos + glm::vec3(0, player.crouched ? .75f : 1.05f, 0);
        if (strikeTime >= 1.f) {
            striking = false;
            mode = Flee;
            target = onGround(root + glm::normalize(root - player.pos + glm::vec3(.01f, 0, 0)) * 12.f);
            if (!animalClearPath(root, target, Footprint)) target = root;
            timer = 6.f;
        }
        return;
    }
    if (jumping) {
        jumpTime += dt / jumpDuration;
        if (jumpTime >= 1.f) {
            jumping = false;
            if (mode == Lunge) mode = Chase;
            return;
        }
        if (prey && prey->alive() && jumpTime < .32f) {
            const float left = (.65f - jumpTime) * jumpDuration;
            jumpEnd = onGround(prey->position() + prey->velocity() * left);
        }
        const float t = glm::clamp((jumpTime - .18f) / .68f, 0.f, 1.f);
        const float u = t * t * (3.f - 2.f * t);
        const glm::vec3 next = onGround(glm::mix(jumpStart, jumpEnd, u));
        if (!animalClearPath(root, next, Footprint)) { jumping = false; return; }
        actionVelocity = dt > 0 ? glm::vec3(next.x - root.x, 0, next.z - root.z) / dt : glm::vec3(0);
        speed = glm::length(actionVelocity);
        root = next;
        const glm::vec3 dir = jumpEnd - jumpStart;
        if (dir.x * dir.x + dir.z * dir.z > 1e-4f) {
            const float want = glm::degrees(atan2f(dir.z, dir.x));
            heading = remainderf(heading + glm::clamp(remainderf(want - heading, 360.f), -360.f * dt, 360.f * dt), 360.f);
        }
        return;
    }
    if (action < 0) return;
    const QuadrupedSpecies& s = wolfSpecies();
    actionTime += dt / s.actions[action].duration;
    if (actionTime >= 1.f && (action == A::DieLeft || action == A::DieRight)) {
        actionTime = 1.f;    // the final frame stays the pose the body holds
        body.kill(.35f);     // collapsed: lies as it fell
        return;
    }
    const glm::vec3 centre = body.centre();
    const float bodySpeed = dt > 0 ? glm::length(glm::vec2(centre.x - lastCentre.x, centre.z - lastCentre.z)) / dt : 0.f;
    lastCentre = centre;
    if (actionTime >= 1.f) {
        // A burst start hands on the pace the body really reached, so plan and body agree.
        if (action == A::StartRun || action == A::StartSprint || action == A::StartRun2 || action == A::StartSprint2)
            speed = bodySpeed;
        action = -1;
        if (strikeAct) {    // struck: now get away
            mode = Flee;
            target = onGround(root + glm::normalize(root - player.pos + glm::vec3(.01f, 0, 0)) * 12.f);
            if (!animalClearPath(root, target, Footprint)) target = root;
            timer = 6.f;
        } else if (mode == Lunge) mode = Chase;
        return;
    }
    if (action >= A::LeapAhead && action <= A::LeapRight && prey && prey->alive() && actionTime < .3f) homeIn(false);
    const float a = glm::radians(actionHeading);
    const glm::vec3 f(cosf(a), 0, sinf(a)), r(-sinf(a), 0, cosf(a));
    const glm::vec3 next = onGround(actionStart + f * (actionReach * gait.actionChannel(action, A::Forward, actionTime))
                                    + r * gait.actionChannel(action, A::Side, actionTime, actionMirror));
    // Blocked, or about to slip somewhere it could not walk back out of: stop short.
    if (!animalClearPath(root, next, Footprint) || !animalClearPath(next, actionStart, Footprint)) { action = -1; return; }
    actionVelocity = dt > 0 ? glm::vec3(next.x - root.x, 0, next.z - root.z) / dt : glm::vec3(0);
    speed = glm::length(actionVelocity);
    root = next;
    heading = remainderf(actionHeading + gait.actionChannel(action, A::Turn, actionTime, actionMirror), 360.f);
}
